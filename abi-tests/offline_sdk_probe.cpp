// Offline probe for observed Vivox SDK configuration and message layouts.
// It intentionally uses rejected initialization and uninitialized requests only;
// it does not test plugin dispatch or accepted-request ownership.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "sdk_fingerprint.h"
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>

namespace {
using Config = int (*)(void*, unsigned int);
using Initialize = int (*)(const void*, std::size_t);
using Create = void (*)(void**);
using Issue = int (*)(void*, int*);
using Dequeue = int (*)(void**);
using Destroy = void (*)(void*);
using Uninitialize = int (*)();
using Duplicate = char* (*)(const char*);
using RequestTypeName = const char* (*)(std::uint32_t);

struct Factory {
	const char* name;
	std::uint32_t subtype;
};

struct EventFactory {
	const char* name;
	std::uint32_t subtype;
	std::initializer_list<std::size_t> stringOffsets;
};

// Offsets are build-specific observations, not verified struct declarations.
std::uint32_t read32(const void* ptr, std::size_t offset) {
	std::uint32_t value;
	std::memcpy(&value, static_cast<const unsigned char*>(ptr) + offset, sizeof(value));
	return value;
}

std::uint64_t read64(const void* ptr, std::size_t offset) {
	std::uint64_t value;
	std::memcpy(&value, static_cast<const unsigned char*>(ptr) + offset, sizeof(value));
	return value;
}

void write32(void* ptr, std::size_t offset, std::uint32_t value) {
	std::memcpy(static_cast<unsigned char*>(ptr) + offset, &value, sizeof(value));
}

void* readPointer(const void* ptr, std::size_t offset) {
	void* value;
	std::memcpy(&value, static_cast<const unsigned char*>(ptr) + offset, sizeof(value));
	return value;
}

void writePointer(void* ptr, std::size_t offset, void* value) {
	std::memcpy(static_cast<unsigned char*>(ptr) + offset, &value, sizeof(value));
}

template <typename T>
T resolve(HMODULE library, const char* name) {
	FARPROC address = GetProcAddress(library, name);
	if (!address) std::fprintf(stderr, "Missing export: %s\n", name);
	return reinterpret_cast<T>(address);
}
}

int wmain(int argc, wchar_t** argv) {
	if (argc != 2) {
		std::fwprintf(stderr, L"Usage: offline_sdk_probe <absolute SDK DLL path>\n");
		return 2;
	}
	HANDLE file = CreateFileW(argv[1], GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE) {
		std::fprintf(stderr, "Cannot open SDK: %lu\n", GetLastError());
		return 2;
	}
	// Keep the checked file open without write sharing until the DLL is unloaded.
	if (!sdk_probe::fingerprint(file)) {
		std::fprintf(stderr, "SDK SHA-256 verification failed; refusing offline tests\n");
		CloseHandle(file);
		return 2;
	}
	HMODULE library = LoadLibraryExW(argv[1], nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
	if (!library) {
		std::fprintf(stderr, "LoadLibraryExW failed: %lu\n", GetLastError());
		CloseHandle(file);
		return 2;
	}
	auto config = resolve<Config>(library, "vx_get_default_config3");
	auto initialize = resolve<Initialize>(library, "vx_initialize3");
	auto issue = resolve<Issue>(library, "vx_issue_request3");
	auto getMessage = resolve<Dequeue>(library, "vx_get_message");
	auto destroy = resolve<Destroy>(library, "vx_destroy_message");
	auto uninitialize = resolve<Uninitialize>(library, "vx_uninitialize");
	auto duplicate = resolve<Duplicate>(library, "vx_strdup");
	auto requestTypeName = resolve<RequestTypeName>(library, "vx_get_request_type_string");
	if (!config || !initialize || !issue || !getMessage || !destroy || !uninitialize || !duplicate || !requestTypeName) {
		FreeLibrary(library);
		CloseHandle(file);
		return 2;
	}

	int failures = 0;
	auto check = [&](bool condition, const char* description) {
		std::printf("%s: %s\n", condition ? "PASS" : "FAIL", description);
		if (!condition) ++failures;
	};
	// The observed common timestamp resembles FILETIME in milliseconds, not a proven SDK type.
	auto checkTimestamp = [&](const void* message, const char* name) {
		FILETIME time;
		GetSystemTimeAsFileTime(&time);
		std::uint64_t now = ((static_cast<std::uint64_t>(time.dwHighDateTime) << 32) |
			time.dwLowDateTime) / 10000;
		std::uint64_t stamp = read64(message, 8);
		std::uint64_t difference = stamp > now ? stamp - now : now - stamp;
		bool correct = stamp == read64(message, 0x10) && difference <= 300000;
		std::printf("%s: %s common timestamp fields\n", correct ? "PASS" : "FAIL", name);
		if (!correct) ++failures;
	};
	// Each destructor-owned field needs a separate allocation from the SDK allocator.
	auto populate = [&](void* object, const char* name, std::initializer_list<std::size_t> offsets) {
		bool success = true;
		for (std::size_t offset : offsets) {
			if (readPointer(object, offset)) {
				std::fprintf(stderr, "FAIL: %s field +0x%zx unexpectedly populated\n", name, offset);
				++failures;
				success = false;
				continue;
			}
			char* value = duplicate("offline-probe");
			if (!value) {
				std::fprintf(stderr, "FAIL: vx_strdup returned null for %s +0x%zx\n", name, offset);
				++failures;
				success = false;
				continue;
			}
			writePointer(object, offset, value);
		}
		return success;
	};
	std::array<unsigned char, 0x220> bytes;
	bytes.fill(0xA5);
	int result = config(bytes.data(), 0x218);
	check(result == 0, "default config succeeds");
	check(read32(bytes.data(), 0) == 1 && read32(bytes.data(), 4) == 1 &&
		  read32(bytes.data(), 8) >= 1 && read32(bytes.data(), 8) <= 2048 &&
		  read32(bytes.data(), 12) >= 1 && read32(bytes.data(), 12) <= 50 &&
		  read32(bytes.data(), 16) >= 1 && read32(bytes.data(), 16) <= 50,
		  "default config meets observed initialization checks");
	bool guard = true;
	for (std::size_t i = 0x218; i < bytes.size(); ++i) guard &= bytes[i] == 0xA5;
	check(guard, "default config respects supplied buffer length");
	bytes.fill(0xA5);
	result = config(bytes.data(), 16);
	guard = true;
	for (std::size_t i = 16; i < bytes.size(); ++i) guard &= bytes[i] == 0xA5;
	check(result == 0 && read32(bytes.data(), 0) == 1 && read32(bytes.data(), 4) == 1 && guard,
		"short config copies defaults without overwriting guard");
	bytes.fill(0xA5);
	result = config(bytes.data(), static_cast<unsigned int>(bytes.size()));
	guard = true;
	for (std::size_t i = 0x218; i < bytes.size(); ++i) guard &= bytes[i] == 0;
	check(result == 0 && guard, "larger config zeroes bytes beyond known defaults");
	check(config(nullptr, 0x218) == -1, "null config returns -1");

	// Only deliberately invalid configurations are passed to initialize; acceptance aborts the probe.
	struct InvalidConfig {
		std::size_t offset;
		std::uint32_t value;
	};
	const InvalidConfig invalidConfigs[] = {
		{0, 0}, {4, 0}, {8, 0}, {8, 2049}, {12, 0}, {12, 51}, {16, 0}, {16, 51},
	};
	for (const auto& invalid : invalidConfigs) {
		if (config(bytes.data(), 0x218) != 0) {
			std::fprintf(stderr, "FAIL: cannot obtain default configuration\n");
			return 1;
		}
		write32(bytes.data(), invalid.offset, invalid.value);
		result = initialize(bytes.data(), 0x218);
		if (result == 0) {
			std::fprintf(stderr, "FAIL: invalid config unexpectedly initialized the SDK\n");
			int cleanup = uninitialize();
			std::fprintf(stderr, "SDK cleanup returned %d\n", cleanup);
			return 1;
		}
		bool correct = result == 0x3F0;
		std::printf("%s: initialize rejects config +0x%zx = %u\n",
			correct ? "PASS" : "FAIL", invalid.offset, invalid.value);
		if (!correct) ++failures;
	}
	for (std::size_t offset : {std::size_t{0x200}, std::size_t{0x208}}) {
		if (config(bytes.data(), 0x218) != 0) {
			std::fprintf(stderr, "FAIL: cannot obtain default configuration\n");
			return 1;
		}
		if (readPointer(bytes.data(), 0x200) || readPointer(bytes.data(), 0x208)) {
			std::fprintf(stderr, "FAIL: default paired pointers are unexpectedly populated\n");
			return 1;
		}
		writePointer(bytes.data(), offset, reinterpret_cast<void*>(static_cast<std::uintptr_t>(1)));
		result = initialize(bytes.data(), 0x218);
		if (result == 0) {
			std::fprintf(stderr, "FAIL: mismatched config pointers unexpectedly initialized the SDK\n");
			int cleanup = uninitialize();
			std::fprintf(stderr, "SDK cleanup returned %d\n", cleanup);
			return 1;
		}
		bool correct = result == 0x3F0;
		std::printf("%s: initialize rejects unpaired pointer at +0x%zx\n", correct ? "PASS" : "FAIL", offset);
		if (!correct) ++failures;
	}

	// Sentinels detect output writes on rejected, uninitialized operations.
	void* sentinel = reinterpret_cast<void*>(static_cast<std::uintptr_t>(1));
	void* message = sentinel;
	result = getMessage(&message);
	check(result == 0x3F4 && message == sentinel, "uninitialized dequeue rejects without changing output");
	check(uninitialize() == 0x3F4, "uninitialized shutdown returns 0x3F4");
	int count = 0x12345678;
	result = issue(nullptr, &count);
	check(result == 0x3F0 && count == 0x12345678, "null request rejects without changing count");

	const Factory factories[] = {
		{"vx_req_connector_create_create", 1},
		{"vx_req_connector_initiate_shutdown_create", 2},
		{"vx_req_account_anonymous_login_create", 131},
		{"vx_req_sessiongroup_create_create", 6},
		{"vx_req_sessiongroup_add_session_create", 8},
		{"vx_req_aux_get_render_devices_create", 87},
		{"vx_req_aux_get_capture_devices_create", 88},
	};
	for (const auto& factory : factories) {
		auto create = resolve<Create>(library, factory.name);
		if (!create) { ++failures; continue; }
		void* request = nullptr;
		create(&request);
		if (!request) {
			std::fprintf(stderr, "FAIL: %s returned null\n", factory.name);
			++failures;
			continue;
		}
		bool correct = read32(request, 0) == 1 && read32(request, 0x18) == factory.subtype;
		std::printf("%s: %s kind and subtype\n", correct ? "PASS" : "FAIL", factory.name);
		if (!correct) ++failures;
		checkTimestamp(request, factory.name);
		count = 0x12345678;
		result = issue(request, &count);
		correct = result == 0x3F4 && count == 0x12345678 &&
			read32(request, 0) == 1 && read32(request, 0x18) == factory.subtype;
		std::printf("%s: %s uninitialized rejection\n", correct ? "PASS" : "FAIL", factory.name);
		if (!correct) ++failures;
		if (factory.subtype == 1) {
			write32(request, 0, 2);
			count = 0x12345678;
			result = issue(request, &count);
			check(result == 0x3F0 && count == 0x12345678, "invalid kind rejected before initialization check");
			write32(request, 0, 1);
			for (std::uint32_t subtype : {0u, 137u}) {
				write32(request, 0x18, subtype);
				count = 0x12345678;
				result = issue(request, &count);
				check(result == 0x3F0 && count == 0x12345678, "out-of-range subtype rejected before initialization check");
			}
			write32(request, 0x18, factory.subtype);
		}
		bool populated = factory.subtype == 1 || factory.subtype == 2 || factory.subtype == 131 ||
			factory.subtype == 6 || factory.subtype == 8;
		bool populatedCorrectly = true;
		if (populated) {
			const std::size_t extra = (factory.subtype == 1 || factory.subtype == 2) ? 0x38 :
				factory.subtype == 131 ? 0x78 : factory.subtype == 6 ? 0x58 : 0x68;
			populatedCorrectly = populate(request, factory.name, {0x20, 0x30, extra});
		}
		destroy(request);
		if (populated && populatedCorrectly)
			std::printf("PASS: %s destroyed with SDK-allocated fields\n", factory.name);
	}
	const char* additionalFactories[] = {
		"vx_req_connector_mute_local_mic_create",
		"vx_req_session_set_participant_mute_for_me_create",
		"vx_req_connector_set_local_mic_volume_create",
		"vx_req_connector_set_local_speaker_volume_create",
		"vx_req_aux_set_render_device_create",
		"vx_req_session_set_participant_volume_for_me_create",
		"vx_req_aux_set_capture_device_create",
		"vx_req_connector_mute_local_speaker_create",
		"vx_req_session_text_connect_create",
		"vx_req_session_media_disconnect_create",
		"vx_req_session_media_connect_create",
		"vx_req_sessiongroup_set_tx_no_session_create",
		"vx_req_sessiongroup_set_tx_all_sessions_create",
		"vx_req_sessiongroup_set_tx_session_create",
		"vx_req_sessiongroup_remove_session_create",
		"vx_req_account_logout_create",
		"vx_req_account_control_communications_create",
		"vx_req_session_text_disconnect_create",
		"vx_req_session_set_local_speaker_volume_create",
	};
	for (const char* name : additionalFactories) {
		auto create = resolve<Create>(library, name);
		if (!create) { ++failures; continue; }
		void* request = nullptr;
		create(&request);
		if (!request) {
			std::fprintf(stderr, "FAIL: %s returned null\n", name);
			++failures;
			continue;
		}
		std::uint32_t subtype = read32(request, 0x18);
		const char* typeName = requestTypeName(subtype);
		std::string expected(name + 3);
		expected.erase(expected.size() - std::strlen("_create"));
		bool controlCommunications = expected == "req_account_control_communications";
		bool nameMatches = typeName && (controlCommunications ?
			(subtype == 136 && *typeName == '\0') : expected == typeName);
		bool correct = read32(request, 0) == 1 && nameMatches;
		count = 0x12345678;
		result = issue(request, &count);
		correct = correct && result == 0x3F4 && count == 0x12345678;
		std::printf("%s: %s subtype %u (%s), uninitialized rejection\n",
			correct ? "PASS" : "FAIL", name, subtype, typeName ? typeName : "null");
		if (!correct) ++failures;
		destroy(request);
	}
	// These offsets exercise observed event cleanup, not complete usable event payloads.
	const EventFactory events[] = {
		{"vx_evt_media_stream_updated_create", 20, {0x20, 0x28, 0x30, 0x40, 0x50, 0x58}},
		{"vx_evt_text_stream_updated_create", 21, {0x20, 0x28, 0x30, 0x48}},
		{"vx_evt_participant_added_create", 26, {0x20, 0x28, 0x30, 0x38, 0x40, 0x48, 0x58, 0x68, 0x70, 0x78}},
		{"vx_evt_participant_removed_create", 27, {0x20, 0x28, 0x30, 0x38, 0x40, 0x50, 0x58}},
		{"vx_evt_participant_updated_create", 28, {0x20, 0x28, 0x30, 0x38, 0x70, 0x80, 0x88}},
		{"vx_evt_media_completion_create", 33, {}},
	};
	for (const auto& factory : events) {
		auto create = resolve<Create>(library, factory.name);
		if (!create) { ++failures; continue; }
		void* event = nullptr;
		create(&event);
		if (!event) {
			std::fprintf(stderr, "FAIL: %s returned null\n", factory.name);
			++failures;
			continue;
		}
		bool correct = read32(event, 0) == 3 && read32(event, 0x18) == factory.subtype;
		if (factory.subtype == 20) correct = correct && read32(event, 0x48) == 1;
		std::printf("%s: %s kind, subtype and applicable defaults\n", correct ? "PASS" : "FAIL", factory.name);
		if (!correct) ++failures;
		checkTimestamp(event, factory.name);
		bool populatedCorrectly = populate(event, factory.name, factory.stringOffsets);
		destroy(event);
		if (factory.stringOffsets.size() && populatedCorrectly)
			std::printf("PASS: %s destroyed with SDK-allocated fields\n", factory.name);
	}
	if (!FreeLibrary(library)) {
		std::fprintf(stderr, "FreeLibrary failed: %lu\n", GetLastError());
		++failures;
	}
	if (!CloseHandle(file)) {
		std::fprintf(stderr, "CloseHandle failed: %lu\n", GetLastError());
		++failures;
	}
	return failures ? 1 : 0;
}
