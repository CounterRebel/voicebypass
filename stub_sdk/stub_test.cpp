// Isolated loader/export/connector smoke test for the replacement DLL.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <atomic>
#include <initializer_list>
#include <string>

template <typename T>
T resolve(HMODULE library, const char* name) {
	FARPROC address = GetProcAddress(library, name);
	if (!address) std::fprintf(stderr, "Missing export: %s\n", name);
	return reinterpret_cast<T>(address);
}

namespace {
struct CallbackContext {
	int (*enqueued_count)();
	std::atomic<int> calls{0};
	std::atomic<int> visible_messages{0};
};
std::atomic<int> logging_slot_calls{0};
void callback(void* value) {
	auto* context = static_cast<CallbackContext*>(value);
	context->visible_messages.store(context->enqueued_count());
	context->calls.fetch_add(1);
}
void loggingSlot(void*) { logging_slot_calls.fetch_add(1); }
}

int main(int argc, char** argv) {
	if (argc != 2) { std::fprintf(stderr, "Usage: stub_test <vivoxsdk_x64.dll>\n"); return 2; }
	std::wstring path;
	int chars = MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, nullptr, 0);
	if (chars <= 0) return 2;
	path.resize(static_cast<std::size_t>(chars));
	MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, &path[0], chars);
	HMODULE library = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
	if (!library) { std::fprintf(stderr, "LoadLibrary failed: %lu\n", GetLastError()); return 1; }
	using Config = int (*)(void*, unsigned int);
	using Initialize = int (*)(const void*, std::size_t);
	using Create = void (*)(void**);
	using Issue = int (*)(void*, int*);
	using LegacyIssue = int (*)(void*);
	using GetMessage = int (*)(void**);
	using Destroy = void (*)(void*);
	using Duplicate = char* (*)(const char*);
	using Error = const char* (*)(unsigned int);
	using Uninitialize = int (*)();
	using EnqueueEvent = int (*)(unsigned int);
	using EnqueueParticipantUpdate = int (*)(int, double);
	using EnqueuedCount = int (*)();
	using AttachedCleanCount = int (*)();
	auto getConfig = resolve<Config>(library, "vx_get_default_config3");
	auto initialize = resolve<Initialize>(library, "vx_initialize3");
	auto createConnector = resolve<Create>(library, "vx_req_connector_create_create");
	auto issue = resolve<Issue>(library, "vx_issue_request3");
	auto legacyIssue = resolve<LegacyIssue>(library, "vx_issue_request");
	auto getMessage = resolve<GetMessage>(library, "vx_get_message");
	auto destroy = resolve<Destroy>(library, "vx_destroy_message");
	auto duplicate = resolve<Duplicate>(library, "vx_strdup");
	auto error = resolve<Error>(library, "vx_get_error_string");
	auto uninitialize = resolve<Uninitialize>(library, "vx_uninitialize");
	auto enqueueEvent = resolve<EnqueueEvent>(library, "vx_stub_enqueue_event");
	auto enqueueParticipantUpdate = resolve<EnqueueParticipantUpdate>(library, "vx_stub_enqueue_participant_update");
	auto enqueuedCount = resolve<EnqueuedCount>(library, "vx_stub_enqueued_count");
	auto attachedCleanCount = resolve<AttachedCleanCount>(library, "vx_stub_attached_clean_count");
	using PendingNotifications = int (*)();
	auto pendingNotifications = resolve<PendingNotifications>(library, "vx_stub_pending_notifications");
	// Notifications are delivered from a dedicated background thread (never
	// inline within vx_issue_request3/vx_stub_enqueue_event), so any
	// assertion on the callback's observed side effects must first wait for
	// it to actually run.
	auto waitDrained = [&](int timeoutMs = 2000) {
		for (int waited = 0; waited < timeoutMs; waited += 5) {
			if (!pendingNotifications || pendingNotifications() == 0) return true;
			Sleep(5);
		}
		return pendingNotifications && pendingNotifications() == 0;
	};
	auto drainMessages = [&]() {
		void* message = nullptr;
		while (getMessage(&message) == 0 && message != nullptr) {
			destroy(message);
			message = nullptr;
		}
	};
	if (!getConfig || !initialize || !createConnector || !issue || !legacyIssue || !getMessage || !destroy || !duplicate || !error || !uninitialize || !enqueueEvent || !enqueueParticipantUpdate || !enqueuedCount || !attachedCleanCount || !pendingNotifications) {
		FreeLibrary(library); return 1;
	}
	unsigned char config[0x218]{};
	int failures = 0;
	bool ok = getConfig(config, sizeof(config)) == 0;
	bool rejectedInputOk = getConfig(nullptr, sizeof(config)) == -1 && initialize(nullptr, sizeof(config)) == 0x3F0 &&
		initialize(config, 16) == 0x3F0;
	unsigned char shortConfig[16]{};
	bool shortGetOk = getConfig(shortConfig, sizeof(shortConfig)) == 0 &&
		getMessage(nullptr) == 0x3F0;
	rejectedInputOk = rejectedInputOk && shortGetOk;
	std::printf("%s: rejected null, short, and null-output inputs\n", rejectedInputOk ? "PASS" : "FAIL");
	if (!rejectedInputOk) ++failures;
	void* uninitializedRequest = nullptr;
	createConnector(&uninitializedRequest);
	void* uninitializedMessage = reinterpret_cast<void*>(static_cast<std::uintptr_t>(1));
	int uninitializedCount = 0x12345678;
	int uninitializedIssue = uninitializedRequest ? issue(uninitializedRequest, &uninitializedCount) : 0x3F0;
	int uninitializedDequeue = getMessage(&uninitializedMessage);
	bool uninitializedCorrect = uninitializedIssue == 0x3F4 && uninitializedCount == 0x12345678 &&
		uninitializedDequeue == 0x3F4 && uninitializedMessage == reinterpret_cast<void*>(static_cast<std::uintptr_t>(1));
	bool invalidBeforeInit = issue(nullptr, &uninitializedCount) == 0x3F0 && uninitializedCount == 0x12345678;
	if (uninitializedRequest) {
		std::uint32_t invalidKind = 2, validKind = 1, invalidSubtype = 137, validSubtype = 1;
		std::memcpy(uninitializedRequest, &invalidKind, sizeof(invalidKind));
		invalidBeforeInit = issue(uninitializedRequest, &uninitializedCount) == 0x3F0 &&
			uninitializedCount == 0x12345678 && invalidBeforeInit;
		std::memcpy(uninitializedRequest, &validKind, sizeof(validKind));
		std::memcpy(static_cast<unsigned char*>(uninitializedRequest) + 0x18, &invalidSubtype, sizeof(invalidSubtype));
		invalidBeforeInit = issue(uninitializedRequest, &uninitializedCount) == 0x3F0 &&
			uninitializedCount == 0x12345678 && invalidBeforeInit;
		std::memcpy(static_cast<unsigned char*>(uninitializedRequest) + 0x18, &validSubtype, sizeof(validSubtype));
	} else invalidBeforeInit = false;
	std::printf("%s: invalid requests rejected before initialization check without changing output\n", invalidBeforeInit ? "PASS" : "FAIL");
	if (!invalidBeforeInit) ++failures;
	if (uninitializedRequest) destroy(uninitializedRequest);
	std::printf("%s: uninitialized request and dequeue behavior\n", uninitializedCorrect ? "PASS" : "FAIL");
	if (!uninitializedCorrect) ++failures;
	CallbackContext callbackContext{enqueuedCount};
	void* context = &callbackContext;
	void* notify = reinterpret_cast<void*>(callback);
	void* logging = reinterpret_cast<void*>(loggingSlot);
	std::memcpy(config + 0x180, &context, sizeof(context));
	std::memcpy(config + 0x188, &logging, sizeof(logging));
	bool loggingOnlyOk = initialize(config, sizeof(config)) == 0 && enqueueEvent(20) == 0 &&
		logging_slot_calls.load() == 0 && callbackContext.calls.load() == 0;
	loggingOnlyOk = uninitialize() == 0 && loggingOnlyOk;
	std::printf("%s: logging slot alone is not a notification callback\n", loggingOnlyOk ? "PASS" : "FAIL");
	if (!loggingOnlyOk) ++failures;
	std::memcpy(config + 0x190, &notify, sizeof(notify));
	ok = ok && initialize(config, sizeof(config)) == 0;
	void* request = nullptr;
	createConnector(&request);
	ok = ok && request != nullptr;
	int count = -1;
	ok = ok && issue(request, &count) == 0 && count == 1;
	bool pendingCountOk = count == 1;
	void* invalidRequest = nullptr;
	createConnector(&invalidRequest);
	if (invalidRequest) {
		std::uint32_t invalidKind = 2;
		std::memcpy(static_cast<unsigned char*>(invalidRequest), &invalidKind, sizeof(invalidKind));
		int invalidKindCount = 0x12345678;
		bool invalidKindRejected = issue(invalidRequest, &invalidKindCount) == 0x3F0 && invalidKindCount == 0x12345678;
		pendingCountOk = pendingCountOk && invalidKindRejected && enqueuedCount() == 1;
		std::uint32_t originalKind = 1;
		std::memcpy(static_cast<unsigned char*>(invalidRequest), &originalKind, sizeof(originalKind));
		std::uint32_t invalidSubtype = 137;
		std::memcpy(static_cast<unsigned char*>(invalidRequest) + 0x18, &invalidSubtype, sizeof(invalidSubtype));
		int invalidSubtypeCount = 0x12345678;
		bool invalidSubtypeRejected = issue(invalidRequest, &invalidSubtypeCount) == 0x3F0 && invalidSubtypeCount == 0x12345678;
		bool invalidStillCallable = invalidRequest != nullptr;
		ok = ok && pendingCountOk && invalidKindRejected && invalidSubtypeRejected && invalidStillCallable;
		destroy(invalidRequest);
	}
	// Wait for the connector response's notification to actually run before
	// dequeuing: notify is delivered asynchronously now (see waitDrained's
	// comment above), so the callback is no longer guaranteed to run before
	// the host drains the queue the way an inline/synchronous callback was.
	waitDrained();
	void* response = nullptr;
	ok = ok && getMessage(&response) == 0 && response != nullptr;
	std::uint32_t kind = 0, subtype = 0, status1 = 0, status2 = 0;
	if (response) {
		std::memcpy(&kind, static_cast<unsigned char*>(response), sizeof(kind));
		std::memcpy(&subtype, static_cast<unsigned char*>(response) + 0x18, sizeof(subtype));
		std::memcpy(&status1, static_cast<unsigned char*>(response) + 0x1C, sizeof(status1));
		std::memcpy(&status2, static_cast<unsigned char*>(response) + 0x20, sizeof(status2));
	}
	bool connectorStatusOk = (STUB_SYNTHETIC_SUCCESS_RESPONSES || STUB_CONNECTOR_CREATE_SUCCESS) ? status1 == 0 && status2 == 0 :
		status1 == 1 && status2 == 0x7FFF0002 &&
		std::strcmp(error(status2), "Request is not implemented in the isolated stub") == 0;
	ok = ok && kind == 2 && subtype == 1 && connectorStatusOk;
	void* attachedRequest = nullptr;
	if (response) std::memcpy(&attachedRequest, static_cast<unsigned char*>(response) + 0x30, sizeof(attachedRequest));
	bool pointerIdentityOk = attachedRequest == request;
	std::printf("%s: accepted response retains exact request pointer\n", pointerIdentityOk ? "PASS" : "FAIL");
	if (!pointerIdentityOk) ++failures;
	waitDrained();
	bool callbackOk = callbackContext.calls.load() == 1 && callbackContext.visible_messages.load() == 1 &&
		logging_slot_calls.load() == 0;
	std::printf("%s: notification uses context and sees the queued response\n", callbackOk ? "PASS" : "FAIL");
	if (!callbackOk) ++failures;
	void* emptyMessage = reinterpret_cast<void*>(static_cast<std::uintptr_t>(1));
	int emptyDequeue = getMessage(&emptyMessage);
	ok = ok && emptyDequeue == -1 && emptyMessage == reinterpret_cast<void*>(static_cast<std::uintptr_t>(1));
	char* copy = duplicate("stub-text");
	ok = ok && copy != nullptr && std::strcmp(copy, "stub-text") == 0;
	std::free(copy);
	if (response) destroy(response);
	else if (request) destroy(request);
	bool destroyReleasedAttachedRequest = attachedCleanCount != nullptr && attachedCleanCount() == 1;
	std::printf("%s: destroying response transfers one attached request cleanup\n",
		destroyReleasedAttachedRequest ? "PASS" : "FAIL");
	if (!destroyReleasedAttachedRequest) ++failures;
	response = nullptr;
	ok = ok && uninitialize() == 0;
	std::printf("%s: connector response and lifecycle exports\n", ok ? "PASS" : "FAIL");
	if (!ok) ++failures;

	ok = initialize(config, sizeof(config)) == 0;
	const char* matrix[] = {
		"vx_req_connector_initiate_shutdown_create", "vx_req_connector_create_create", "vx_req_account_anonymous_login_create",
		"vx_req_sessiongroup_create_create", "vx_req_sessiongroup_add_session_create",
		"vx_req_aux_get_render_devices_create", "vx_req_aux_get_capture_devices_create",
		"vx_req_account_logout_create", "vx_req_sessiongroup_remove_session_create",
		"vx_req_sessiongroup_set_tx_session_create", "vx_req_sessiongroup_set_tx_all_sessions_create",
		"vx_req_sessiongroup_set_tx_no_session_create", "vx_req_session_media_connect_create",
		"vx_req_session_media_disconnect_create", "vx_req_session_set_local_speaker_volume_create",
		"vx_req_session_set_participant_volume_for_me_create", "vx_req_session_set_participant_mute_for_me_create",
		"vx_req_connector_mute_local_mic_create", "vx_req_connector_mute_local_speaker_create",
		"vx_req_connector_set_local_mic_volume_create", "vx_req_connector_set_local_speaker_volume_create",
		"vx_req_aux_set_render_device_create", "vx_req_aux_set_capture_device_create",
		"vx_req_session_text_connect_create", "vx_req_session_text_disconnect_create",
		"vx_req_account_control_communications_create"
	};
	std::uint32_t subtypes[] = {2, 1, 131, 6, 8, 87, 88, 4, 9, 13, 14, 15, 18, 19, 23, 26, 27, 61, 62, 63, 64, 89, 90, 114, 115, 136};
	static_assert(sizeof(matrix) / sizeof(matrix[0]) == sizeof(subtypes) / sizeof(subtypes[0]), "matrix size mismatch");
	bool matrixOk = ok;
	for (std::size_t i = 0; i < sizeof(matrix) / sizeof(matrix[0]); ++i) {
		auto create = resolve<Create>(library, matrix[i]);
		void* matrixRequest = nullptr;
		if (!create) { matrixOk = false; continue; }
		create(&matrixRequest);
		int matrixCount = -1;
		void* matrixResponse = nullptr;
		bool issued = false;
		if (i % 2 == 0) {
			issued = matrixRequest != nullptr && issue(matrixRequest, &matrixCount) == 0;
		} else {
			auto legacySubmit = reinterpret_cast<LegacyIssue>(legacyIssue);
			issued = matrixRequest != nullptr && legacySubmit(matrixRequest) == 0;
			matrixCount = 1;
		}
		bool one = issued && matrixCount == 1 && getMessage(&matrixResponse) == 0 && matrixResponse != nullptr;
		std::uint32_t responseKind = 0, responseSubtype = 0, status = 0, errorCode = 0;
		void* retainedRequest = nullptr;
		if (matrixResponse) {
			auto* bytes = static_cast<unsigned char*>(matrixResponse);
			std::memcpy(&responseKind, bytes, sizeof(responseKind));
			std::memcpy(&responseSubtype, bytes + 0x18, sizeof(responseSubtype));
			std::memcpy(&status, bytes + 0x1C, sizeof(status));
			std::memcpy(&errorCode, bytes + 0x20, sizeof(errorCode));
			std::memcpy(&retainedRequest, bytes + 0x30, sizeof(retainedRequest));
			if (subtypes[i] == 87 || subtypes[i] == 88) {
				std::uint32_t deviceCount = 1;
				void* array = nullptr;
				void* defaultSystem = nullptr;
				void* defaultCommunication = nullptr;
				void* unconditional = nullptr;
				std::memcpy(&deviceCount, bytes + 0x40, sizeof(deviceCount));
				std::memcpy(&array, bytes + 0x48, sizeof(array));
				std::memcpy(&defaultSystem, bytes + 0x50, sizeof(defaultSystem));
				std::memcpy(&defaultCommunication, bytes + 0x58, sizeof(defaultCommunication));
				std::memcpy(&unconditional, bytes + 0x60, sizeof(unconditional));
				// vivox-abi-findings.txt: both device-enumeration response
				// handlers unconditionally dereference response +0x60 (and
				// its +0x00/+0x08 strings) even for a zero-length list, so a
				// nonzero +0x20 "not implemented" failure was found live to
				// make the plugin retry forever instead of failing cleanly.
				// A real response is status 0, non-null +0x50/+0x58/+0x60
				// device objects, AND a non-empty +0x40/+0x48 list -- a real
				// UT4 live session showed an empty list leaves the voice
				// settings device dropdown with zero selectable entries
				// (only its own hardcoded "Use Default Input Device"
				// placeholder), even though the +0x50/+0x58/+0x60 fields
				// were already correct. One list entry, distinct from the
				// +0x50/+0x58/+0x60 objects (the SDK frees all of these
				// independently; aliasing would double-free), is the
				// minimum a real menu needs to show a selectable device.
				void* listEntry = nullptr;
				if (array) std::memcpy(&listEntry, array, sizeof(listEntry));
				one = one && status == 0 && errorCode == 0 && deviceCount == 1 && array && listEntry &&
					listEntry != defaultSystem && listEntry != defaultCommunication && listEntry != unconditional &&
					defaultSystem && defaultCommunication && unconditional;
			} else if (subtypes[i] == 2) {
				// vivox-abi-findings.txt: connector-shutdown teardown drains
				// messages waiting for a subtype-2 response with no loop
				// timeout; a failing response can leave that path waiting
				// indefinitely. This is unconditional (not gated by
				// STUB_SYNTHETIC_SUCCESS_RESPONSES) because the subtype-2
				// handler only reads response +0x1C and plugin-owned state,
				// never an SDK-populated response field.
				one = one && status == 0 && errorCode == 0;
			} else if (STUB_CONNECTOR_CREATE_SUCCESS && subtypes[i] == 1) {
				one = one && status == 0 && errorCode == 0;
			} else if (STUB_CONNECTOR_CREATE_SUCCESS && STUB_LOGIN_SUCCESS && subtypes[i] == 131) {
				one = one && status == 0 && errorCode == 0;
			} else if (STUB_CONNECTOR_CREATE_SUCCESS && STUB_LOGIN_SUCCESS && subtypes[i] == 4) {
				one = one && status == 0 && errorCode == 0;
			} else if (subtypes[i] == 27 || subtypes[i] == 61 || subtypes[i] == 89 || subtypes[i] == 90) {
				one = one && status == 0 && errorCode == 0;
			} else if (STUB_CONNECTOR_CREATE_SUCCESS && STUB_LOGIN_SUCCESS && STUB_GROUP_CREATE_SUCCESS && subtypes[i] == 6) {
				one = one && status == 0 && errorCode == 0;
				std::uint32_t echo = 0;
				std::memcpy(&echo, static_cast<unsigned char*>(matrixResponse) + 0x40, sizeof(echo));
				one = one && echo != 0;
			} else if (STUB_CONNECTOR_CREATE_SUCCESS && STUB_LOGIN_SUCCESS && STUB_GROUP_CREATE_SUCCESS && STUB_SESSION_ADD_SUCCESS && subtypes[i] == 8) {
				one = one && status == 0 && errorCode == 0;
				if (STUB_PARTICIPANT_ADDED_SUCCESS) {
					// A real session-add success also queues a synthesized
					// participant-added event (subtype 26) right behind the
					// response; drain and validate it here before the generic
					// drainMessages() below silently discards it.
					void* followUp = nullptr;
					bool gotFollowUp = getMessage(&followUp) == 0 && followUp != nullptr;
					if (gotFollowUp) {
						std::uint32_t followKind = 0, followSubtype = 0, followFlag = 0;
						void* followUri = nullptr;
						auto* followBytes = static_cast<unsigned char*>(followUp);
						std::memcpy(&followKind, followBytes, sizeof(followKind));
						std::memcpy(&followSubtype, followBytes + 0x18, sizeof(followSubtype));
						std::memcpy(&followUri, followBytes + 0x38, sizeof(followUri));
						std::memcpy(&followFlag, followBytes + 0x80, sizeof(followFlag));
						bool uriOk = followUri != nullptr &&
							std::strncmp(static_cast<const char*>(followUri), "sip:", 4) == 0;
						one = one && followKind == 3 && followSubtype == 26 && followFlag != 0 && uriOk;
						destroy(followUp);
					} else {
						one = false;
					}
#if STUB_REAL_AUDIO
					void* initialUpdate = nullptr;
					bool gotInitialUpdate = getMessage(&initialUpdate) == 0 && initialUpdate != nullptr;
					if (gotInitialUpdate) {
						auto* updateBytes = static_cast<unsigned char*>(initialUpdate);
						std::uint32_t updateKind = 0, updateSubtype = 0, updateSpeaking = 1, updateFlags = 0, currentUser = 0;
						std::memcpy(&updateKind, updateBytes, sizeof(updateKind));
						std::memcpy(&updateSubtype, updateBytes + 0x18, sizeof(updateSubtype));
						std::memcpy(&updateSpeaking, updateBytes + 0x44, sizeof(updateSpeaking));
						std::memcpy(&updateFlags, updateBytes + 0x58, sizeof(updateFlags));
						std::memcpy(&currentUser, updateBytes + 0x90, sizeof(currentUser));
						one = one && updateKind == 3 && updateSubtype == 28 && updateSpeaking == 0 &&
							(updateFlags & 1) != 0 && currentUser == 1;
						destroy(initialUpdate);
					} else {
						one = false;
					}
#endif
				}
			} else if (STUB_CONNECTOR_CREATE_SUCCESS && STUB_LOGIN_SUCCESS && STUB_GROUP_CREATE_SUCCESS && STUB_SESSION_ADD_SUCCESS && STUB_TRANSMIT_ALL_SUCCESS && subtypes[i] == 14) {
				one = one && status == 0 && errorCode == 0;
			} else if (STUB_SYNTHETIC_SUCCESS_RESPONSES && (subtypes[i] == 1 || subtypes[i] == 6 || subtypes[i] == 8 || subtypes[i] == 131)) {
				one = one && status == 0 && errorCode == 0;
				if (subtypes[i] == 6 || subtypes[i] == 8) {
					std::uint32_t echo = 0;
					std::memcpy(&echo, static_cast<unsigned char*>(matrixResponse) + 0x40, sizeof(echo));
					one = one && echo != 0;
				}
			} else {
				one = one && status == 1 && errorCode == 0x7FFF0002 &&
					std::strcmp(error(errorCode), "Request is not implemented in the isolated stub") == 0;
			}
		}
		one = one && responseKind == 2 && responseSubtype == subtypes[i] && retainedRequest == matrixRequest;
		if (matrixResponse) destroy(matrixResponse);
		else if (!issued && matrixRequest) destroy(matrixRequest);
		drainMessages();
		if (!one) { std::fprintf(stderr, "response mismatch for subtype %u\n", subtypes[i]); matrixOk = false; }
	}
	ok = ok && matrixOk;
	int callbackBeforeMatrixShutdown = callbackContext.calls.load();
	std::printf("%s: imported request response status matrix\n", matrixOk ? "PASS" : "FAIL");
	if (!matrixOk) ++failures;
	void* unknownRequest = nullptr;
	createConnector(&unknownRequest);
	std::uint32_t unknownSubtype = 3;
	if (unknownRequest) std::memcpy(static_cast<unsigned char*>(unknownRequest) + 0x18, &unknownSubtype, sizeof(unknownSubtype));
	int unknownCount = -1;
	bool unknownIssued = unknownRequest && issue(unknownRequest, &unknownCount) == 0;
	void* unknownResponse = nullptr;
	bool unknownOk = unknownIssued && unknownCount == 1 && getMessage(&unknownResponse) == 0 && unknownResponse;
	if (unknownResponse) {
		std::uint32_t status = 0, code = 0;
		std::memcpy(&status, static_cast<unsigned char*>(unknownResponse) + 0x1C, sizeof(status));
		std::memcpy(&code, static_cast<unsigned char*>(unknownResponse) + 0x20, sizeof(code));
		unknownOk = unknownOk && status == 1 && code == 0x7FFF0002;
		destroy(unknownResponse);
	} else if (!unknownIssued && unknownRequest) destroy(unknownRequest);
	std::printf("%s: in-range unsupported subtype status\n", unknownOk ? "PASS" : "FAIL");
	if (!unknownOk) ++failures;
	waitDrained();
	callbackBeforeMatrixShutdown = callbackContext.calls.load();
	matrixOk = uninitialize() == 0 && enqueuedCount() == 0 &&
		callbackContext.calls.load() == callbackBeforeMatrixShutdown;
	std::printf("%s: matrix lifecycle shutdown\n", matrixOk ? "PASS" : "FAIL");
	if (!matrixOk) ++failures;

	ok = initialize(config, sizeof(config)) == 0;
	const std::uint32_t eventSubtypes[] = {2, 20, 21, 26, 27, 28, 33, 41};
	bool eventOk = ok;
	for (std::uint32_t eventSubtypeInput : eventSubtypes) {
		if (enqueueEvent(eventSubtypeInput) != 0) { eventOk = false; continue; }
		void* event = nullptr;
		if (getMessage(&event) != 0 || !event) { eventOk = false; continue; }
		std::uint32_t eventKind = 0, eventSubtype = 0;
		std::memcpy(&eventKind, static_cast<unsigned char*>(event), sizeof(eventKind));
		std::memcpy(&eventSubtype, static_cast<unsigned char*>(event) + 0x18, sizeof(eventSubtype));
		if (eventKind != 3 || eventSubtype != eventSubtypeInput) eventOk = false;
		if (eventSubtypeInput == 20) {
			std::uint32_t flag = 0;
			std::memcpy(&flag, static_cast<unsigned char*>(event) + 0x48, sizeof(flag));
			if (flag != 1) eventOk = false;
		}
		if (eventSubtypeInput == 41) {
			std::uint32_t hotSwap = 1;
			std::memcpy(&hotSwap, static_cast<unsigned char*>(event) + 0x28, sizeof(hotSwap));
			if (hotSwap != 0) eventOk = false;
		}
		destroy(event);
	}
	std::printf("%s: account, media, text, participant, completion, and hot-swap event shapes\n", eventOk ? "PASS" : "FAIL");
	if (!eventOk) ++failures;
	bool participantUpdateOk = enqueueParticipantUpdate(1, 0.25) == 0;
	void* participantUpdate = nullptr;
	if (participantUpdateOk) participantUpdateOk = getMessage(&participantUpdate) == 0 && participantUpdate != nullptr;
	if (participantUpdate) {
		auto* bytes = static_cast<unsigned char*>(participantUpdate);
		std::uint32_t updateKind = 0, updateSubtype = 0, muted = 1, speaking = 0, flags = 0, currentUser = 0;
		double energyValue = 0.0;
		void* group = nullptr;
		void* session = nullptr;
		void* uri = nullptr;
		std::memcpy(&updateKind, bytes, sizeof(updateKind));
		std::memcpy(&updateSubtype, bytes + 0x18, sizeof(updateSubtype));
		std::memcpy(&group, bytes + 0x28, sizeof(group));
		std::memcpy(&session, bytes + 0x30, sizeof(session));
		std::memcpy(&uri, bytes + 0x38, sizeof(uri));
		std::memcpy(&muted, bytes + 0x40, sizeof(muted));
		std::memcpy(&speaking, bytes + 0x44, sizeof(speaking));
		std::memcpy(&energyValue, bytes + 0x50, sizeof(energyValue));
		std::memcpy(&flags, bytes + 0x58, sizeof(flags));
		std::memcpy(&currentUser, bytes + 0x90, sizeof(currentUser));
		participantUpdateOk = participantUpdateOk && updateKind == 3 && updateSubtype == 28 && group && session && uri &&
			std::strcmp(static_cast<const char*>(group), "test-group") == 0 &&
			std::strcmp(static_cast<const char*>(session), "test-session") == 0 &&
			std::strcmp(static_cast<const char*>(uri), "sip:test-participant@stub") == 0 &&
			muted == 0 && speaking == 1 && energyValue == 0.25 && (flags & 1) != 0 && currentUser == 1;
		destroy(participantUpdate);
	}
	std::printf("%s: participant speaking-update ABI fields\n", participantUpdateOk ? "PASS" : "FAIL");
	if (!participantUpdateOk) ++failures;
	eventOk = enqueueEvent(0) == 0x3F0;
	std::printf("%s: invalid synthetic event rejected\n", eventOk ? "PASS" : "FAIL");
	if (!eventOk) ++failures;
	void* pendingRequest = nullptr;
	createConnector(&pendingRequest);
	int pendingCount = -1;
	bool eventCountOk = pendingRequest && issue(pendingRequest, &pendingCount) == 0 && pendingCount == 1;
	void* pendingResponse = nullptr;
	if (eventCountOk) eventCountOk = getMessage(&pendingResponse) == 0 && pendingResponse != nullptr;
	if (pendingResponse) destroy(pendingResponse); else if (pendingRequest) destroy(pendingRequest);
	std::printf("%s: dequeued events do not reduce submitted response count\n", eventCountOk ? "PASS" : "FAIL");
	if (!eventCountOk) ++failures;
	ok = uninitialize() == 0;

	callbackContext.calls.store(0);
	bool lifecycleOk = initialize(config, sizeof(config)) == 0 && enqueueEvent(20) == 0 && enqueuedCount() == 1;
	waitDrained();
	bool callbackRequeueOk = lifecycleOk && callbackContext.calls.load() == 1;
	if (lifecycleOk) lifecycleOk = uninitialize() == 0;
	callbackContext.calls.store(0);
	void* afterShutdown = reinterpret_cast<void*>(static_cast<std::uintptr_t>(1));
	int dequeueAfterShutdown = lifecycleOk ? getMessage(&afterShutdown) : 0x3F4;
	lifecycleOk = lifecycleOk && dequeueAfterShutdown == 0x3F4 &&
		afterShutdown == reinterpret_cast<void*>(static_cast<std::uintptr_t>(1)) && enqueuedCount() == 0;
	lifecycleOk = lifecycleOk && initialize(config, sizeof(config)) == 0;
	void* reinitializedMessage = reinterpret_cast<void*>(static_cast<std::uintptr_t>(1));
	int reinitializedDequeue = lifecycleOk ? getMessage(&reinitializedMessage) : 0;
	lifecycleOk = lifecycleOk && reinitializedDequeue == -1 &&
		reinitializedMessage == reinterpret_cast<void*>(static_cast<std::uintptr_t>(1));
	void* recycleRequest = nullptr;
	if (lifecycleOk) {
		createConnector(&recycleRequest);
		int recycleCount = -1;
		lifecycleOk = recycleRequest != nullptr && issue(recycleRequest, &recycleCount) == 0 && recycleCount == 1;
		void* recycleResponse = nullptr;
		lifecycleOk = lifecycleOk && getMessage(&recycleResponse) == 0 && recycleResponse != nullptr;
		if (recycleResponse) destroy(recycleResponse); else if (recycleRequest) destroy(recycleRequest);
	}
	lifecycleOk = lifecycleOk && uninitialize() == 0;
	bool callbackResetOk = lifecycleOk && callbackContext.calls.load() == 1;
	std::printf("%s: shutdown queue cleanup and reinitialization\n", lifecycleOk ? "PASS" : "FAIL");
	std::printf("%s: reinitialized request callback works after shutdown cleared it\n",
		callbackRequeueOk && callbackResetOk ? "PASS" : "FAIL");
	if (!(callbackRequeueOk && callbackResetOk)) ++failures;
	if (!lifecycleOk) ++failures;

	bool cleanupOk = initialize(config, sizeof(config)) == 0;
	auto createLogin = resolve<Create>(library, "vx_req_account_anonymous_login_create");
	void* queuedConnector = nullptr;
	void* queuedLogin = nullptr;
	if (cleanupOk && createLogin) {
		createConnector(&queuedConnector);
		createLogin(&queuedLogin);
	}
	int connectorCount = -1, loginCount = -1;
	bool connectorIssued = queuedConnector && issue(queuedConnector, &connectorCount) == 0;
	bool loginIssued = queuedLogin && issue(queuedLogin, &loginCount) == 0;
	cleanupOk = cleanupOk && connectorIssued && loginIssued && connectorCount == 1 && loginCount == 2 &&
		enqueuedCount() == 2;
	if (!connectorIssued && queuedConnector) destroy(queuedConnector);
	if (!loginIssued && queuedLogin) destroy(queuedLogin);
	int shutdownResult = uninitialize();
	cleanupOk = cleanupOk && shutdownResult == 0 && enqueuedCount() == 0 && attachedCleanCount() == 2;
	std::printf("%s: shutdown cleans both queued response attachments\n", cleanupOk ? "PASS" : "FAIL");
	if (!cleanupOk) ++failures;

	const char* sizedFactories[] = {
		"vx_req_session_set_participant_mute_for_me_create",
		"vx_req_session_set_participant_volume_for_me_create",
		"vx_req_session_media_connect_create",
		"vx_req_session_media_disconnect_create"
	};
	bool requestFieldsOk = true;
	for (std::size_t i = 0; i < sizeof(sizedFactories) / sizeof(sizedFactories[0]); ++i) {
		auto factory = resolve<Create>(library, sizedFactories[i]);
		void* sizedRequest = nullptr;
		if (factory) factory(&sizedRequest);
		if (!sizedRequest) { requestFieldsOk = false; continue; }
		auto* bytes = static_cast<unsigned char*>(sizedRequest);
		if (i == 2) {
			std::uint32_t first = 1, second = 0;
			std::memcpy(&first, bytes + 0x58, sizeof(first));
			std::memcpy(&second, bytes + 0x5C, sizeof(second));
			if (first != 0 || second != 0xFFFFFFFF) requestFieldsOk = false;
		} else if (i == 0) {
			std::uint32_t muteDefault = 0;
			std::memcpy(&muteDefault, bytes + 0x44, sizeof(muteDefault));
			if (muteDefault != 1) requestFieldsOk = false;
		}
		std::uint32_t value = 7;
		std::memcpy(bytes + (i == 2 ? 0x5C : 0x40), &value, sizeof(value));
		if (i == 0) std::memcpy(bytes + 0x44, &value, sizeof(value));
		destroy(sizedRequest);
	}
	std::printf("%s: observed request fields and media defaults\n", requestFieldsOk ? "PASS" : "FAIL");
	if (!requestFieldsOk) ++failures;

	const char* exports[] = {
		"vx_req_connector_mute_local_mic_create","vx_req_session_set_participant_mute_for_me_create",
		"vx_req_connector_set_local_mic_volume_create","vx_req_connector_set_local_speaker_volume_create",
		"vx_req_aux_get_render_devices_create","vx_req_aux_get_capture_devices_create",
		"vx_req_aux_set_render_device_create","vx_req_session_set_participant_volume_for_me_create",
		"vx_req_aux_set_capture_device_create","vx_req_connector_mute_local_speaker_create",
		"vx_req_session_text_connect_create","vx_req_session_media_disconnect_create","vx_req_session_media_connect_create",
		"vx_req_sessiongroup_set_tx_no_session_create","vx_req_sessiongroup_set_tx_all_sessions_create",
		"vx_req_sessiongroup_set_tx_session_create","vx_req_sessiongroup_remove_session_create",
		"vx_req_sessiongroup_add_session_create","vx_req_sessiongroup_create_create","vx_req_account_logout_create",
		"vx_req_account_anonymous_login_create","vx_req_connector_initiate_shutdown_create","vx_req_connector_create_create",
		"vx_destroy_message","vx_uninitialize","vx_get_default_config3","vx_initialize3","vx_issue_request3",
		"vx_issue_request","vx_get_message","vx_strdup","vx_get_error_string",
		"vx_req_account_control_communications_create","vx_req_session_text_disconnect_create",
		"vx_req_session_set_local_speaker_volume_create"
	};
	bool exportsOk = true;
	for (const char* name : exports) exportsOk = GetProcAddress(library, name) != nullptr && exportsOk;
	std::printf("%s: all 35 imports exported\n", exportsOk ? "PASS" : "FAIL");
	if (!exportsOk) ++failures;
	FreeLibrary(library);
	return failures ? 1 : 0;
}
