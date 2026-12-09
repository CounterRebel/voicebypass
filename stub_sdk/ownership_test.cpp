// Isolated checks for mapped SDK request, response and event ownership; no UT4 process is used.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

template <typename T>
T resolve(HMODULE library, const char* name) {
	FARPROC address = GetProcAddress(library, name);
	if (!address) std::fprintf(stderr, "Missing export: %s\n", name);
	return reinterpret_cast<T>(address);
}

namespace {
using Create = void (*)(void**);
using Duplicate = char* (*)(const char*);
struct TestCase {
	const char* factory;
	std::uint32_t subtype;
	std::vector<std::size_t> requestFields;
	std::vector<std::size_t> responseFields;
};

bool fillFields(void* object, const std::vector<std::size_t>& offsets, Duplicate duplicate) {
	bool ok = true;
	for (std::size_t offset : offsets) {
		void* existing = nullptr;
		std::memcpy(&existing, static_cast<unsigned char*>(object) + offset, sizeof(existing));
		if (existing) { ok = false; continue; }
		char* value = duplicate("owned-field");
		if (!value) { ok = false; continue; }
		std::memcpy(static_cast<unsigned char*>(object) + offset, &value, sizeof(value));
	}
	return ok;
}
}

int main(int argc, char** argv) {
	if (argc != 2) { std::fprintf(stderr, "Usage: ownership_test <vivoxsdk_x64.dll>\n"); return 2; }
	int chars = MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, nullptr, 0);
	if (chars <= 0) return 2;
	std::wstring path(static_cast<std::size_t>(chars), L'\0');
	if (!MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, &path[0], chars)) return 2;
	HMODULE library = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
	if (!library) { std::fprintf(stderr, "LoadLibrary failed: %lu\n", GetLastError()); return 2; }
	using Config = int (*)(void*, unsigned int);
	using Initialize = int (*)(const void*, std::size_t);
	using Issue = int (*)(void*, int*);
	using GetMessage = int (*)(void**);
	using Destroy = void (*)(void*);
	using Uninitialize = int (*)();
	using Count = int (*)();
	using EnqueueEvent = int (*)(unsigned int);
	auto config = resolve<Config>(library, "vx_get_default_config3");
	auto initialize = resolve<Initialize>(library, "vx_initialize3");
	auto issue = resolve<Issue>(library, "vx_issue_request3");
	auto getMessage = resolve<GetMessage>(library, "vx_get_message");
	auto destroy = resolve<Destroy>(library, "vx_destroy_message");
	auto duplicate = resolve<Duplicate>(library, "vx_strdup");
	auto uninitialize = resolve<Uninitialize>(library, "vx_uninitialize");
	auto fieldCount = resolve<Count>(library, "vx_stub_owned_field_clean_count");
	auto attachedCount = resolve<Count>(library, "vx_stub_attached_clean_count");
	auto enqueueEvent = resolve<EnqueueEvent>(library, "vx_stub_enqueue_event");
	auto drainMessages = [&]() {
		void* message = nullptr;
		while (getMessage(&message) == 0 && message != nullptr) {
			destroy(message);
			message = nullptr;
		}
	};
	if (!config || !initialize || !issue || !getMessage || !destroy || !duplicate || !uninitialize || !fieldCount || !attachedCount || !enqueueEvent) {
		FreeLibrary(library); return 2;
	}
	const TestCase cases[] = {
		{"vx_req_connector_create_create", 1, {0x20,0x30,0x38,0x50,0x58,0x60,0x70,0x88,0x90,0x98,0xA8}, {0x28,0x38,0x40,0x48}},
		{"vx_req_connector_initiate_shutdown_create", 2, {0x20,0x30,0x38}, {0x28,0x38}},
		{"vx_req_account_logout_create", 4, {0x20,0x30,0x38}, {0x28,0x38}},
		{"vx_req_sessiongroup_create_create", 6, {0x20,0x30,0x40,0x48,0x50,0x58}, {0x28,0x38,0x40}},
		{"vx_req_sessiongroup_add_session_create", 8, {0x20,0x30,0x38,0x40,0x48,0x68,0x70}, {0x28,0x38,0x40}},
		{"vx_req_sessiongroup_remove_session_create", 9, {0x20,0x30,0x38}, {0x28,0x38}},
		{"vx_req_sessiongroup_set_tx_session_create", 13, {0x20,0x30,0x38}, {0x28,0x38}},
		{"vx_req_sessiongroup_set_tx_all_sessions_create", 14, {0x20,0x30}, {0x28,0x38}},
		{"vx_req_sessiongroup_set_tx_no_session_create", 15, {0x20,0x30}, {0x28,0x38}},
		{"vx_req_session_media_connect_create", 18, {0x20,0x30,0x38,0x48,0x50}, {0x28,0x38}},
		{"vx_req_session_media_disconnect_create", 19, {0x20,0x30,0x38}, {0x28,0x38}},
		{"vx_req_session_set_local_speaker_volume_create", 23, {0x20,0x30}, {0x28,0x38}},
		{"vx_req_session_set_participant_volume_for_me_create", 26, {0x20,0x30,0x38}, {0x28,0x38}},
		{"vx_req_session_set_participant_mute_for_me_create", 27, {0x20,0x30,0x38}, {0x28,0x38}},
		{"vx_req_connector_mute_local_mic_create", 61, {0x20,0x30}, {0x28,0x38}},
		{"vx_req_connector_mute_local_speaker_create", 62, {0x20,0x30}, {0x28,0x38}},
		{"vx_req_connector_set_local_mic_volume_create", 63, {0x20,0x30}, {0x28,0x38}},
		{"vx_req_connector_set_local_speaker_volume_create", 64, {0x20,0x30}, {0x28,0x38}},
		{"vx_req_aux_set_render_device_create", 89, {0x20,0x30}, {0x28,0x38}},
		{"vx_req_aux_set_capture_device_create", 90, {0x20,0x30}, {0x28,0x38}},
		{"vx_req_session_text_connect_create", 114, {0x20,0x30,0x38}, {0x28,0x38}},
		{"vx_req_session_text_disconnect_create", 115, {0x20,0x30,0x38}, {0x28,0x38}},
		{"vx_req_account_anonymous_login_create", 131, {0x20,0x30,0x38,0x50,0x58,0x60,0x68,0x78,0x80,0x88}, {0x28,0x38,0x40,0x58,0x60}},
		{"vx_req_account_control_communications_create", 136, {0x20,0x30,0x40}, {0x28,0x38,0x40}},
		// vivox-abi-findings.txt documents these constructors (size 0x30) but
		// gives no destructor RVA or freed-field list for them, unlike every
		// other mapped subtype above. This stub's destroyRequest() therefore
		// frees no request-side fields for 87/88 (the conservative choice
		// pending further evidence); requestFields is intentionally empty to
		// pin that current, undecided-but-safe behavior rather than guess at
		// what a real destructor might free. The response always fails
		// (device enumeration is never synthesized as successful, see
		// README.txt), so only the universal +0x28/+0x38 response fields apply.
		{"vx_req_aux_get_render_devices_create", 87, {}, {0x28,0x38}},
		{"vx_req_aux_get_capture_devices_create", 88, {}, {0x28,0x38}}
	};
	unsigned char settings[0x218]{};
	if (config(settings, sizeof(settings)) != 0 || initialize(settings, sizeof(settings)) != 0) {
		std::fprintf(stderr, "Unable to initialize stub\n"); FreeLibrary(library); return 2;
	}
	int failures = 0;
	for (const auto& test : cases) {
		auto create = resolve<Create>(library, test.factory);
		if (!create) { ++failures; continue; }
		bool correct = true;
		// Detected in mode 1 and reused in mode 2: whether this DLL build
		// pre-populates response +0x40 for subtype 6 (see note below). Mode 2
		// never inspects the response directly (it must stay queued for
		// vx_uninitialize to drain), so it cannot detect this itself.
		bool sessionGroupPrepopulatesGroupName = false;
		for (int mode = 0; mode < 3; ++mode) {
			void* request = nullptr;
			create(&request);
			if (!request) { correct = false; continue; }
			std::uint32_t subtype = 0;
			std::memcpy(&subtype, static_cast<unsigned char*>(request) + 0x18, sizeof(subtype));
			if (subtype != test.subtype || !fillFields(request, test.requestFields, duplicate)) correct = false;
			char* unowned = nullptr;
			if (test.subtype == 89 || test.subtype == 90) {
				unowned = duplicate("unowned");
				if (!unowned) correct = false;
				std::memcpy(static_cast<unsigned char*>(request) + 0x28, &unowned, sizeof(unowned));
			}
			int before = fieldCount();
			int attachmentsBefore = attachedCount();
			std::size_t expected = test.requestFields.size();
			if (mode == 0) {
				destroy(request);
			} else {
				int pending = -1;
				if (issue(request, &pending) != 0) { destroy(request); correct = false; }
				else if (mode == 1) {
					void* response = nullptr;
					if (pending != 1 || getMessage(&response) != 0 || !response) correct = false;
					if (response) {
						std::vector<std::size_t> fieldsToFill = test.responseFields;
						if (test.subtype == 6 || test.subtype == 8) {
							// vivoxsdk_x64.cpp pre-populates response +0x40 with an owned
							// string for the traced session-group success path, to avoid the
							// null-pointer crash on session create/add. For subtype 6 the
							// findings show the plugin *compares* this string against state
							// initialized from the request's own +0x58, so the stub echoes
							// that exact request field ("owned-field", per fillFields above)
							// rather than an empty placeholder. Subtype 8's traced success
							// handler never reads response +0x40, so it stays an empty
							// non-null guard there. The default fail-by-default build leaves
							// +0x40 null, but for the synthetic-success matrix it must be a
							// non-null field and destroy() must free it.
							void* existingGroupName = nullptr;
							std::memcpy(&existingGroupName, static_cast<unsigned char*>(response) + 0x40, sizeof(existingGroupName));
							if (existingGroupName) {
								sessionGroupPrepopulatesGroupName = true;
								const char* expectedGroupName = (test.subtype == 6) ? "owned-field" : "";
								if (std::strcmp(static_cast<char*>(existingGroupName), expectedGroupName) != 0) correct = false;
								fieldsToFill.erase(std::remove(fieldsToFill.begin(), fieldsToFill.end(), static_cast<std::size_t>(0x40)), fieldsToFill.end());
							}
						}
							if (!fillFields(response, fieldsToFill, duplicate)) correct = false;
							expected += test.responseFields.size();
							if (STUB_SYNTHETIC_SUCCESS_RESPONSES && (test.subtype == 6 || test.subtype == 8)) expected += 7;
							// A real session-add success also queues a synthesized
							// participant-added event (subtype 26) behind the response
							// when STUB_PARTICIPANT_ADDED_SUCCESS is on (see
							// queueParticipantAddedEvent in vivoxsdk_x64.cpp); its
							// destructor frees exactly three non-null fields (+0x28
							// group, +0x30 session, +0x38 URI), and drainMessages()
							// below pops and destroys it along with the response.
							if (STUB_SESSION_ADD_SUCCESS && STUB_PARTICIPANT_ADDED_SUCCESS && test.subtype == 8) {
								expected += 3;
#if STUB_REAL_AUDIO
								expected += 3;
#endif
							}
							destroy(response);
							drainMessages();
						}
				} else {
					int shutdownResult = uninitialize();
					if (pending != 1 || shutdownResult != 0) correct = false;
					// The still-queued response is drained and destroyed internally
					// by vx_uninitialize, which frees the same pre-populated +0x40
					// field detected above (mode 1 runs first and sets the flag).
					if ((test.subtype == 6 || test.subtype == 8) && sessionGroupPrepopulatesGroupName) ++expected;
					if (STUB_SYNTHETIC_SUCCESS_RESPONSES && (test.subtype == 6 || test.subtype == 8)) expected += 7;
					// Same accounting as the mode-1 branch above, but here
					// vx_uninitialize drains and destroys the queued participant-
					// added event instead of drainMessages().
					if (STUB_SESSION_ADD_SUCCESS && STUB_PARTICIPANT_ADDED_SUCCESS && test.subtype == 8) {
						expected += 3;
#if STUB_REAL_AUDIO
						expected += 3;
#endif
					}
				}
				if (attachedCount() != attachmentsBefore + 1) correct = false;
			}
			if (fieldCount() - before != static_cast<int>(expected)) correct = false;
			if (unowned) {
				if (std::strcmp(unowned, "unowned") != 0) correct = false;
				std::free(unowned);
			}
			if (mode == 2 && initialize(settings, sizeof(settings)) != 0) {
				std::fprintf(stderr, "Unable to reinitialize stub\n"); FreeLibrary(library); return 2;
			}
		}
		std::printf("%s: request and response ownership for subtype %u\n", correct ? "PASS" : "FAIL", test.subtype);
		if (!correct) ++failures;
	}
	struct EventCase {
		std::uint32_t subtype;
		std::initializer_list<std::size_t> fields;
	};
	const EventCase events[] = {
		{2, {0x20, 0x30, 0x40, 0x48}},
		{20, {0x20, 0x28, 0x30, 0x40, 0x50, 0x58}},
		{21, {0x20, 0x28, 0x30, 0x48}},
		{26, {0x20, 0x28, 0x30, 0x38, 0x40, 0x48, 0x58, 0x68, 0x70, 0x78}},
		{27, {0x20, 0x28, 0x30, 0x38, 0x40, 0x50, 0x58}},
		{28, {0x20, 0x28, 0x30, 0x38, 0x70, 0x80, 0x88}},
		{41, {0x20}}
	};
	for (const auto& test : events) {
		bool correct = true;
		// Check each field in isolation as well as all fields populated together.
		for (std::size_t iteration = 0; iteration <= test.fields.size(); ++iteration) {
			if (enqueueEvent(test.subtype) != 0) { correct = false; continue; }
			void* event = nullptr;
			if (getMessage(&event) != 0 || !event) { correct = false; continue; }
			std::uint32_t kind = 0, subtype = 0;
			std::memcpy(&kind, event, sizeof(kind));
			std::memcpy(&subtype, static_cast<unsigned char*>(event) + 0x18, sizeof(subtype));
			if (kind != 3 || subtype != test.subtype) correct = false;
			int before = fieldCount();
			std::size_t expected = 0, index = 0;
			bool participantEvent = (test.subtype == 26 || test.subtype == 27 || test.subtype == 28);
			if (participantEvent) {
				// vivoxsdk_x64.cpp's createEvent() pre-populates participant event
				// +0x38 with an owned empty string, unconditionally, on every
				// event: vivox-abi-findings.txt states the add/remove/update
				// handlers pass +0x38 to a URI parser that calls strstr on it
				// "without a preceding null check", so a null value there is a
				// confirmed, unconditional crash, not merely a suspected one.
				// Unlike the other fields below, this one is never null to begin
				// with, so it must be excluded from fillFields and counted toward
				// expected on every iteration, not just the one nominally testing
				// offset 0x38.
				void* existingUri = nullptr;
				std::memcpy(&existingUri, static_cast<unsigned char*>(event) + 0x38, sizeof(existingUri));
				if (!existingUri || std::strcmp(static_cast<char*>(existingUri), "") != 0) correct = false;
				++expected;
			}
			for (std::size_t offset : test.fields) {
				if (offset == 0x38 && participantEvent) { ++index; continue; }
				if (iteration == test.fields.size() || iteration == index) {
					if (!fillFields(event, {offset}, duplicate)) correct = false;
					else ++expected;
				}
				++index;
			}
			destroy(event);
			drainMessages();
			if (fieldCount() - before != static_cast<int>(expected)) correct = false;
		}
		std::printf("%s: event ownership fields for subtype %u\n", correct ? "PASS" : "FAIL", test.subtype);
		if (!correct) ++failures;
	}
	bool nestedOk = enqueueEvent(20) == 0;
	void* mediaEvent = nullptr;
	if (nestedOk) nestedOk = getMessage(&mediaEvent) == 0 && mediaEvent != nullptr;
	if (mediaEvent) {
		void* nested = std::calloc(1, 0x50);
		if (!nested) nestedOk = false;
		else {
			if (!fillFields(nested, {0x38, 0x48}, duplicate)) nestedOk = false;
			std::memcpy(static_cast<unsigned char*>(mediaEvent) + 0x60, &nested, sizeof(nested));
			int before = fieldCount();
			destroy(mediaEvent);
			mediaEvent = nullptr;
			if (fieldCount() - before != 3) nestedOk = false;
		}
		if (mediaEvent) destroy(mediaEvent);
	}
	std::printf("%s: media event nested object and fields\n", nestedOk ? "PASS" : "FAIL");
	if (!nestedOk) ++failures;
	if (uninitialize() != 0) ++failures;
	FreeLibrary(library);
	return failures ? 1 : 0;
}
