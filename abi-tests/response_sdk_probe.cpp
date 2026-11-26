// Offline, build-specific Vivox response and event ABI/ownership probe.
// This does not initialize the SDK, submit requests, or exercise plugin dispatch.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "sdk_fingerprint.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace {
using CreateRequest = void (*)(void**);
using CreateResponse = void* (*)(const std::uint32_t*);
using Destroy = void (*)(void*);
using Duplicate = char* (*)(const char*);
using CreateDevice = void (*)(void**);
using CreateDevices = void (*)(int, void***);
using Allocate = void* (*)(std::size_t);

// The layouts are observed byte offsets, not verified C++ types or alignment.
std::uint32_t read32(const void* ptr, std::size_t offset) {
	std::uint32_t result;
	std::memcpy(&result, static_cast<const unsigned char*>(ptr) + offset, sizeof(result));
	return result;
}
std::uint64_t read64(const void* ptr, std::size_t offset) {
	std::uint64_t result;
	std::memcpy(&result, static_cast<const unsigned char*>(ptr) + offset, sizeof(result));
	return result;
}
void write32(void* ptr, std::size_t offset, std::uint32_t value) {
	std::memcpy(static_cast<unsigned char*>(ptr) + offset, &value, sizeof(value));
}
void* readPointer(const void* ptr, std::size_t offset) {
	void* result;
	std::memcpy(&result, static_cast<const unsigned char*>(ptr) + offset, sizeof(result));
	return result;
}
void writePointer(void* ptr, std::size_t offset, void* value) {
	std::memcpy(static_cast<unsigned char*>(ptr) + offset, &value, sizeof(value));
}

template <typename T> T resolve(HMODULE module, const char* name) {
	FARPROC address = GetProcAddress(module, name);
	if (!address) std::fprintf(stderr, "Missing export: %s\n", name);
	return reinterpret_cast<T>(address);
}

struct ResponseCase {
	const char* requestFactory;
	std::uint32_t subtype;
	std::size_t constructorRva;
	std::initializer_list<std::size_t> responseStrings;
	bool populatedDevices;
	std::initializer_list<std::size_t> requestStrings;
};
}

int wmain(int argc, wchar_t** argv) {
	if (argc != 2) {
		std::fwprintf(stderr, L"Usage: response_sdk_probe <absolute SDK DLL path>\n");
		return 2;
	}
	HANDLE file = CreateFileW(argv[1], GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE) {
		std::fprintf(stderr, "Cannot open SDK: %lu\n", GetLastError());
		return 2;
	}
	// Keep the verified file open without write sharing until after the DLL is unloaded.
	if (!sdk_probe::fingerprint(file)) {
		std::fprintf(stderr, "SDK SHA-256 verification failed; refusing internal RVA calls\n");
		CloseHandle(file);
		return 2;
	}
	HMODULE library = LoadLibraryExW(argv[1], nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
	if (!library) {
		std::fprintf(stderr, "Cannot load SDK: %lu\n", GetLastError());
		CloseHandle(file);
		return 2;
	}
	auto destroy = resolve<Destroy>(library, "vx_destroy_message");
	auto duplicate = resolve<Duplicate>(library, "vx_strdup");
	auto createDevice = resolve<CreateDevice>(library, "vx_device_create");
	auto createDevices = resolve<CreateDevices>(library, "vx_devices_create");
	auto allocate = resolve<Allocate>(library, "vx_allocate");
	auto createMediaEvent = resolve<CreateRequest>(library, "vx_evt_media_stream_updated_create");
	if (!destroy || !duplicate || !createDevice || !createDevices || !allocate || !createMediaEvent) {
		FreeLibrary(library);
		CloseHandle(file);
		return 2;
	}
	// Constructor RVAs and independently freed string offsets apply only to the fingerprinted SDK.
	const ResponseCase cases[] = {
		{"vx_req_connector_create_create", 1, 0xA7BB0, {0x28, 0x38, 0x40, 0x48}, false, {}},
		{"vx_req_connector_initiate_shutdown_create", 2, 0xC3A70, {0x28, 0x38}, false, {}},
		{"vx_req_account_logout_create", 4, 0x5F8A0, {0x28, 0x38}, false, {0x20, 0x30, 0x38}},
		{"vx_req_account_anonymous_login_create", 131, 0x6ECE0, {0x28, 0x38, 0x40, 0x58, 0x60}, false, {}},
		{"vx_req_sessiongroup_create_create", 6, 0xDBCD0, {0x28, 0x38, 0x40}, false, {}},
		{"vx_req_sessiongroup_add_session_create", 8, 0xD06E0, {0x28, 0x38, 0x40}, false, {}},
		{"vx_req_sessiongroup_remove_session_create", 9, 0x5F8A0, {0x28, 0x38}, false, {0x20, 0x30, 0x38}},
		{"vx_req_sessiongroup_set_tx_session_create", 13, 0x5F8A0, {0x28, 0x38}, false, {0x20, 0x30, 0x38}},
		{"vx_req_sessiongroup_set_tx_all_sessions_create", 14, 0x5F8A0, {0x28, 0x38}, false, {0x20, 0x30}},
		{"vx_req_sessiongroup_set_tx_no_session_create", 15, 0x5F8A0, {0x28, 0x38}, false, {0x20, 0x30}},
		{"vx_req_session_media_connect_create", 18, 0x5F8A0, {0x28, 0x38}, false, {0x20, 0x30, 0x38, 0x48, 0x50}},
		{"vx_req_session_media_disconnect_create", 19, 0x5F8A0, {0x28, 0x38}, false, {0x20, 0x30, 0x38}},
		{"vx_req_session_set_local_speaker_volume_create", 23, 0x5F8A0, {0x28, 0x38}, false, {0x20, 0x30}},
		{"vx_req_session_set_participant_volume_for_me_create", 26, 0x5F8A0, {0x28, 0x38}, false, {0x20, 0x30, 0x38}},
		{"vx_req_session_set_participant_mute_for_me_create", 27, 0x5F8A0, {0x28, 0x38}, false, {0x20, 0x30, 0x38}},
		{"vx_req_connector_mute_local_mic_create", 61, 0x5F8A0, {0x28, 0x38}, false, {0x20, 0x30}},
		{"vx_req_connector_mute_local_speaker_create", 62, 0x5F8A0, {0x28, 0x38}, false, {0x20, 0x30}},
		{"vx_req_connector_set_local_mic_volume_create", 63, 0x5F8A0, {0x28, 0x38}, false, {0x20, 0x30}},
		{"vx_req_connector_set_local_speaker_volume_create", 64, 0x5F8A0, {0x28, 0x38}, false, {0x20, 0x30}},
		{"vx_req_aux_get_render_devices_create", 87, 0xAE210, {0x28, 0x38}, false, {}},
		{"vx_req_aux_get_capture_devices_create", 88, 0xAB6D0, {0x28, 0x38}, false, {}},
		{"vx_req_aux_set_render_device_create", 89, 0x5F8A0, {0x28, 0x38}, false, {0x20, 0x30}},
		{"vx_req_aux_set_capture_device_create", 90, 0x5F8A0, {0x28, 0x38}, false, {0x20, 0x30}},
		{"vx_req_session_text_connect_create", 114, 0x5F8A0, {0x28, 0x38}, false, {0x20, 0x30, 0x38}},
		{"vx_req_session_text_disconnect_create", 115, 0x5F8A0, {0x28, 0x38}, false, {0x20, 0x30, 0x38}},
		{"vx_req_account_control_communications_create", 136, 0xDED00, {0x28, 0x38, 0x40}, false, {0x20, 0x30, 0x40}},
		{"vx_req_aux_get_render_devices_create", 87, 0xAE210, {0x28, 0x38}, true, {}},
		{"vx_req_aux_get_capture_devices_create", 88, 0xAB6D0, {0x28, 0x38}, true, {}},
	};
	int failures = 0;
	for (const auto& test : cases) {
		auto create = resolve<CreateRequest>(library, test.requestFactory);
		if (!create) { ++failures; continue; }
		void* request = nullptr;
		create(&request);
		if (!request) { std::fprintf(stderr, "Request factory returned null: %s\n", test.requestFactory); ++failures; continue; }
		if (read32(request, 0) != 1 || read32(request, 0x18) != test.subtype) {
			std::fprintf(stderr, "Unexpected request header: %s\n", test.requestFactory);
			destroy(request);
			++failures;
			continue;
		}
		std::uint32_t key[] = {2, test.subtype};
		auto construct = reinterpret_cast<CreateResponse>(reinterpret_cast<std::uintptr_t>(library) + test.constructorRva);
		void* response = construct(key);
		if (!response) { std::fprintf(stderr, "Response constructor returned null: %u\n", test.subtype); destroy(request); ++failures; continue; }
		bool correct = read32(response, 0) == 2 && read32(response, 0x18) == test.subtype &&
			read32(response, 0x1C) == 0 && read32(response, 0x20) == 0 && !readPointer(response, 0x30);
		FILETIME time;
		GetSystemTimeAsFileTime(&time);
		std::uint64_t now = ((static_cast<std::uint64_t>(time.dwHighDateTime) << 32) | time.dwLowDateTime) / 10000;
		std::uint64_t stamp = read64(response, 8);
		correct = correct && stamp == read64(response, 0x10) &&
			(stamp > now ? stamp - now : now - stamp) <= 300000;
		if (test.subtype == 131 && !readPointer(response, 0x50)) correct = false;
		// The media-connect constructor sets a sentinel beyond the shared session fields.
		if (test.subtype == 18 && (read32(request, 0x58) != 0 || read32(request, 0x5C) != 0xFFFFFFFFu)) correct = false;
		if (test.subtype == 23 || test.subtype == 26 || test.subtype == 27 ||
			test.subtype == 63 || test.subtype == 64) {
			std::size_t offset = (test.subtype == 26 || test.subtype == 27) ? 0x40 : 0x38;
			if (read32(request, offset) != 0 || (test.subtype == 27 && read32(request, 0x44) != 1)) correct = false;
			write32(request, offset, 37);
			if (read32(request, offset) != 37) correct = false;
		}
		// Model the observed destructor ownership; every populated string is a distinct SDK allocation.
		writePointer(response, 0x30, request);
		for (std::size_t offset : test.requestStrings) {
			if (readPointer(request, offset)) { correct = false; continue; }
			char* value = duplicate("request-probe");
			if (!value) { correct = false; continue; }
			writePointer(request, offset, value);
		}
		for (std::size_t offset : test.responseStrings) {
			if (readPointer(response, offset)) { correct = false; continue; }
			char* value = duplicate("response-probe");
			if (!value) { correct = false; continue; }
			writePointer(response, offset, value);
		}
		if (test.subtype == 87 || test.subtype == 88) {
			if (read32(response, 0x40) != 0 || readPointer(response, 0x48) || readPointer(response, 0x60)) {
				correct = false;
			} else {
				void* device = nullptr;
				createDevice(&device);
				if (!device) correct = false;
				else {
					char* name = duplicate("default-device");
					char* id = duplicate("device-id");
					writePointer(device, 0, name);
					writePointer(device, 8, id);
					writePointer(response, 0x60, device);
					if (!name || !id) correct = false;
				}
			}
		}
		if (test.populatedDevices) {
			void** devices = nullptr;
			createDevices(3, &devices);
			if (!devices) correct = false;
			else {
				const std::int32_t count = 3;
				std::memcpy(static_cast<unsigned char*>(response) + 0x40, &count, sizeof(count));
				writePointer(response, 0x48, devices);
				for (int i = 0; i < 2; ++i) {
					if (devices[i]) { correct = false; continue; }
					createDevice(&devices[i]);
					if (!devices[i]) { correct = false; continue; }
					char* name = duplicate("listed-device");
					char* id = duplicate("listed-device-id");
					writePointer(devices[i], 0, name);
					writePointer(devices[i], 8, id);
					if (!name || !id) correct = false;
				}
				// A null entry exercises SDK cleanup only; the plugin enumeration loop cannot safely use it.
				if (devices[2]) correct = false;
				for (std::size_t offset : {std::size_t{0x50}, std::size_t{0x58}}) {
					if (readPointer(response, offset)) { correct = false; continue; }
					void* device = nullptr;
					createDevice(&device);
					writePointer(response, offset, device);
					if (!device) { correct = false; continue; }
					char* name = duplicate("additional-device");
					char* id = duplicate("additional-device-id");
					writePointer(device, 0, name);
					writePointer(device, 8, id);
					if (!name || !id) correct = false;
				}
			}
		}
		destroy(response);
		std::printf("%s: response subtype %u defaults and destruction with attached request%s\n",
			correct ? "PASS" : "FAIL", test.subtype, test.populatedDevices ? " and device array" : "");
		if (!correct) ++failures;
	}
	void* event = nullptr;
	createMediaEvent(&event);
	bool mediaCorrect = event && read32(event, 0) == 3 && read32(event, 0x18) == 20 &&
		read32(event, 0x48) == 1 && !readPointer(event, 0x60);
	if (mediaCorrect) {
		// This size covers observed destructor reads, not a proven complete media payload.
		void* nested = allocate(0x50);
		if (!nested) mediaCorrect = false;
		else {
			std::memset(nested, 0, 0x50);
			writePointer(event, 0x60, nested);
			char* first = duplicate("media-nested-first");
			char* second = duplicate("media-nested-second");
			writePointer(nested, 0x38, first);
			writePointer(nested, 0x48, second);
			if (!first || !second) mediaCorrect = false;
		}
	}
	if (event) destroy(event);
	std::printf("%s: media event destruction with separately allocated nested fields\n", mediaCorrect ? "PASS" : "FAIL");
	if (!mediaCorrect) ++failures;
	void* loginEvent = nullptr;
	auto createLoginEvent = reinterpret_cast<CreateRequest>(reinterpret_cast<std::uintptr_t>(library) + 0x5D8D0);
	createLoginEvent(&loginEvent);
	bool loginCorrect = loginEvent && read32(loginEvent, 0) == 3 && read32(loginEvent, 0x18) == 2;
	if (loginCorrect) {
		for (std::size_t offset : {std::size_t{0x20}, std::size_t{0x30}, std::size_t{0x40}, std::size_t{0x48}}) {
			if (readPointer(loginEvent, offset)) { loginCorrect = false; continue; }
			char* value = duplicate("login-event-field");
			if (!value) { loginCorrect = false; continue; }
			writePointer(loginEvent, offset, value);
		}
	}
	if (loginEvent) destroy(loginEvent);
	std::printf("%s: login-state event defaults and destruction with separately allocated fields\n", loginCorrect ? "PASS" : "FAIL");
	if (!loginCorrect) ++failures;
	// The nested +0x30 object has a different deallocation path and remains unpopulated.
	auto createHotSwapEvent = reinterpret_cast<CreateRequest>(reinterpret_cast<std::uintptr_t>(library) + 0x5D800);
	for (std::uint32_t value = 0; value <= 4; ++value) {
		void* hotSwap = nullptr;
		createHotSwapEvent(&hotSwap);
		bool correct = hotSwap && read32(hotSwap, 0) == 3 && read32(hotSwap, 0x18) == 41 &&
			read32(hotSwap, 0x28) == 0 && !readPointer(hotSwap, 0x20) && !readPointer(hotSwap, 0x30);
		if (correct) {
			char* field = duplicate("hot-swap-field");
			if (!field) correct = false;
			else writePointer(hotSwap, 0x20, field);
			write32(hotSwap, 0x28, value);
			if (read32(hotSwap, 0x28) != value) correct = false;
		}
		if (hotSwap) destroy(hotSwap);
		std::printf("%s: hot-swap event defaults and destruction for value %u\n", correct ? "PASS" : "FAIL", value);
		if (!correct) ++failures;
	}
	if (!FreeLibrary(library)) { std::fprintf(stderr, "FreeLibrary failed: %lu\n", GetLastError()); ++failures; }
	if (!CloseHandle(file)) { std::fprintf(stderr, "CloseHandle failed: %lu\n", GetLastError()); ++failures; }
	return failures ? 1 : 0;
}
