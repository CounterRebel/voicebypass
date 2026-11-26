// Isolated checks for the stub's observed configuration and queue failure behavior.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

template <typename T>
T resolve(HMODULE library, const char* name) {
	FARPROC address = GetProcAddress(library, name);
	if (!address) std::fprintf(stderr, "Missing export: %s\n", name);
	return reinterpret_cast<T>(address);
}

namespace {
using Config = int (*)(void*, unsigned int);
using Initialize = int (*)(const void*, std::size_t);
using Uninitialize = int (*)();
using Enqueue = int (*)(unsigned int);
using Count = int (*)();
using Dequeue = int (*)(void**);
using Destroy = void (*)(void*);

void write32(void* object, std::size_t offset, std::uint32_t value) {
	std::memcpy(static_cast<unsigned char*>(object) + offset, &value, sizeof(value));
}
void writePointer(void* object, std::size_t offset, void* value) {
	std::memcpy(static_cast<unsigned char*>(object) + offset, &value, sizeof(value));
}
void callback(void* context) { ++*static_cast<int*>(context); }
}

int main(int argc, char** argv) {
	if (argc != 2) { std::fprintf(stderr, "Usage: config_test <vivoxsdk_x64.dll>\n"); return 2; }
	int chars = MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, nullptr, 0);
	if (chars <= 0) return 2;
	std::wstring path(static_cast<std::size_t>(chars), L'\0');
	if (!MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, &path[0], chars)) return 2;
	HMODULE library = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
	if (!library) { std::fprintf(stderr, "LoadLibrary failed: %lu\n", GetLastError()); return 2; }
	auto config = resolve<Config>(library, "vx_get_default_config3");
	auto initialize = resolve<Initialize>(library, "vx_initialize3");
	auto uninitialize = resolve<Uninitialize>(library, "vx_uninitialize");
	auto enqueue = resolve<Enqueue>(library, "vx_stub_enqueue_event");
	auto count = resolve<Count>(library, "vx_stub_enqueued_count");
	auto getMessage = resolve<Dequeue>(library, "vx_get_message");
	auto destroy = resolve<Destroy>(library, "vx_destroy_message");
	auto pendingNotifications = resolve<Count>(library, "vx_stub_pending_notifications");
	if (!config || !initialize || !uninitialize || !enqueue || !count || !getMessage || !destroy || !pendingNotifications) {
		FreeLibrary(library); return 2;
	}
	// Notifications are delivered from a dedicated background thread (never
	// inline within vx_stub_enqueue_event); wait for one to actually run
	// before asserting on the callback's observed side effects.
	auto waitDrained = [&](int timeoutMs = 2000) {
		for (int waited = 0; waited < timeoutMs; waited += 2) {
			if (pendingNotifications() == 0) return true;
			Sleep(2);
		}
		return pendingNotifications() == 0;
	};
	int failures = 0;
	auto check = [&](bool condition, const char* label) {
		std::printf("%s: %s\n", condition ? "PASS" : "FAIL", label);
		if (!condition) ++failures;
	};
	std::array<unsigned char, 0x218> defaults{};
	if (config(defaults.data(), static_cast<unsigned int>(defaults.size())) != 0) {
		std::fprintf(stderr, "Cannot obtain stub defaults\n"); FreeLibrary(library); return 2;
	}
	bool lengthsOk = true;
	for (unsigned int size = 0; size <= 0x220; ++size) {
		std::array<unsigned char, 0x228> buffer;
		buffer.fill(0xA5);
		if (config(buffer.data(), size) != 0) lengthsOk = false;
		for (std::size_t i = 0; i < buffer.size(); ++i) {
			unsigned char expected = i >= size ? 0xA5 : i < defaults.size() ? defaults[i] : 0;
			if (buffer[i] != expected) lengthsOk = false;
		}
	}
	check(lengthsOk && config(nullptr, 0) == -1, "default config copies every byte prefix and preserves guard bytes");
	unsigned char shortBuffer[16]{};
	check(initialize(nullptr, 0x218) == 0x3F0 && initialize(shortBuffer, sizeof(shortBuffer)) == 0x3F0,
		"null and short stub initialization rejected");
	struct Invalid { std::size_t offset; std::uint32_t value; };
	const Invalid invalid[] = {{0, 0}, {0, 2}, {4, 0}, {4, 2}, {8, 0}, {8, 2049},
		{12, 0}, {12, 51}, {16, 0}, {16, 51}};
	bool invalidOk = true;
	for (const auto& test : invalid) {
		auto settings = defaults;
		write32(settings.data(), test.offset, test.value);
		int result = initialize(settings.data(), settings.size());
		if (result == 0) { uninitialize(); invalidOk = false; }
		else if (result != 0x3F0) invalidOk = false;
		if (enqueue(20) != 0x3F4) invalidOk = false;
	}
	for (std::size_t offset : {std::size_t{0x200}, std::size_t{0x208}}) {
		auto settings = defaults;
		int token = 0;
		writePointer(settings.data(), offset, &token);
		int result = initialize(settings.data(), settings.size());
		if (result == 0) { uninitialize(); invalidOk = false; }
		else if (result != 0x3F0) invalidOk = false;
		if (enqueue(20) != 0x3F4) invalidOk = false;
	}
	check(invalidOk, "invalid scalar ranges and unpaired pointers leave stub uninitialized");
	struct Boundary { std::size_t offset; std::uint32_t value; };
	const Boundary boundaries[] = {{8, 1}, {8, 2048}, {12, 1}, {12, 50}, {16, 1}, {16, 50}};
	bool boundsOk = true;
	for (const auto& boundary : boundaries) {
		auto settings = defaults;
		write32(settings.data(), boundary.offset, boundary.value);
		int result = initialize(settings.data(), settings.size());
		if (result != 0) boundsOk = false;
		else if (uninitialize() != 0) boundsOk = false;
	}
	check(boundsOk, "stub accepts each scalar boundary");
	auto paired = defaults;
	int first = 0, second = 0;
	writePointer(paired.data(), 0x200, &first);
	writePointer(paired.data(), 0x208, &second);
	int pairedResult = initialize(paired.data(), paired.size());
	bool pairOk = pairedResult == 0;
	if (pairedResult == 0 && uninitialize() != 0) pairOk = false;
	check(pairOk, "stub accepts paired non-null configuration pointers");
	check(uninitialize() == 0x3F4, "uninitialized shutdown returns observed error");
	void* sentinel = reinterpret_cast<void*>(static_cast<std::uintptr_t>(1));
	void* message = sentinel;
	check(getMessage(&message) == 0x3F4 && message == sentinel,
		"uninitialized dequeue preserves output");
	int calls = 0;
	auto active = defaults;
	void* context = &calls;
	void* notify = reinterpret_cast<void*>(callback);
	writePointer(active.data(), 0x180, context);
	writePointer(active.data(), 0x190, notify);
	bool activeOk = initialize(active.data(), active.size()) == 0;
	if (activeOk) {
		message = sentinel;
		activeOk = getMessage(&message) == -1 && message == sentinel;
		int enqueueResult = enqueue(20);
		waitDrained();
		activeOk = enqueueResult == 0 && calls == 1 && count() == 1 && activeOk;
		auto invalidActive = defaults;
		write32(invalidActive.data(), 8, 0);
		int rejected = initialize(invalidActive.data(), invalidActive.size());
		int secondEnqueue = enqueue(20);
		waitDrained();
		activeOk = rejected == 0x3F0 && secondEnqueue == 0 && calls == 2 && count() == 2 && activeOk;
		for (int i = 0; i < 2; ++i) {
			message = nullptr;
			int result = getMessage(&message);
			if (result != 0 || !message) activeOk = false;
			if (message) destroy(message);
		}
		if (uninitialize() != 0) activeOk = false;
	}
	check(activeOk, "empty dequeue and rejected reinitialization preserve output, queue and callback");
	FreeLibrary(library);
	return failures ? 1 : 0;
}
