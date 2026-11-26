// Isolated queue lifecycle tests; no game, audio device, or network is used.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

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
using Dequeue = int (*)(void**);
using Destroy = void (*)(void*);
using Create = void (*)(void**);
using Issue = int (*)(void*, int*);
using Count = int (*)();

void writePointer(void* object, std::size_t offset, void* value) {
	std::memcpy(static_cast<unsigned char*>(object) + offset, &value, sizeof(value));
}
struct BlockingCallback {
	HANDLE entered;
	HANDLE release;
	std::atomic<int> calls{0};
	std::atomic<bool> waitFailed{false};
};
void blockingNotify(void* context) {
	auto& state = *static_cast<BlockingCallback*>(context);
	++state.calls;
	SetEvent(state.entered);
	if (WaitForSingleObject(state.release, 5000) != WAIT_OBJECT_0) state.waitFailed = true;
}
struct ReentrantCallback {
	Uninitialize uninitialize;
	Dequeue dequeue;
	Destroy destroy;
	int shutdownResult = 0;
	int dequeueResult = -2;
};
void reentrantNotify(void* context) {
	auto& state = *static_cast<ReentrantCallback*>(context);
	state.shutdownResult = state.uninitialize();
	void* message = nullptr;
	state.dequeueResult = state.dequeue(&message);
	if (message) state.destroy(message);
}
}

int main(int argc, char** argv) {
	if (argc != 2) { std::fprintf(stderr, "Usage: lifecycle_test <vivoxsdk_x64.dll>\n"); return 2; }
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
	auto dequeue = resolve<Dequeue>(library, "vx_get_message");
	auto destroy = resolve<Destroy>(library, "vx_destroy_message");
	auto create = resolve<Create>(library, "vx_req_connector_create_create");
	auto issue = resolve<Issue>(library, "vx_issue_request3");
	auto queueCount = resolve<Count>(library, "vx_stub_enqueued_count");
	auto pendingNotifications = resolve<Count>(library, "vx_stub_pending_notifications");
	if (!config || !initialize || !uninitialize || !enqueue || !dequeue || !destroy || !create || !issue || !queueCount || !pendingNotifications) {
		FreeLibrary(library); return 2;
	}
	// Notifications are delivered from a dedicated background thread (never
	// inline within vx_issue_request3/vx_stub_enqueue_event); wait for one to
	// actually run before asserting on its observed side effects.
	auto waitDrained = [&](int timeoutMs = 3000) {
		for (int waited = 0; waited < timeoutMs; waited += 1) {
			if (pendingNotifications() == 0) return true;
			Sleep(1);
		}
		return pendingNotifications() == 0;
	};
	HANDLE entered = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	HANDLE release = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	HANDLE shutdownDone = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (!entered || !release || !shutdownDone) {
		std::fprintf(stderr, "CreateEvent failed: %lu\n", GetLastError());
		if (entered) CloseHandle(entered);
		if (release) CloseHandle(release);
		if (shutdownDone) CloseHandle(shutdownDone);
		FreeLibrary(library); return 2;
	}
	std::array<unsigned char, 0x218> settings{};
	if (config(settings.data(), static_cast<unsigned int>(settings.size())) != 0) {
		std::fprintf(stderr, "Cannot obtain configuration\n");
		CloseHandle(entered); CloseHandle(release); CloseHandle(shutdownDone); FreeLibrary(library); return 2;
	}
	BlockingCallback state{entered, release};
	writePointer(settings.data(), 0x180, &state);
	writePointer(settings.data(), 0x190, reinterpret_cast<void*>(blockingNotify));
	int failures = 0;
	bool initialized = initialize(settings.data(), settings.size()) == 0;
	if (!initialized) { std::fprintf(stderr, "Cannot initialize stub\n"); CloseHandle(entered); CloseHandle(release); CloseHandle(shutdownDone); FreeLibrary(library); return 2; }
	std::atomic<int> enqueueResult{-2};
	std::atomic<int> shutdownResult{-2};
	std::thread producer([&] { enqueueResult = enqueue(20); });
	bool enteredOk = WaitForSingleObject(entered, 3000) == WAIT_OBJECT_0;
	bool duplicateOk = enteredOk && initialize(settings.data(), settings.size()) == -1 && queueCount() == 1;
	std::thread shutdown([&] { shutdownResult = uninitialize(); SetEvent(shutdownDone); });
	bool stopping = false;
	for (int i = 0; i < 3000; ++i) {
		void* sentinel = reinterpret_cast<void*>(static_cast<std::uintptr_t>(1));
		int result = dequeue(nullptr);
		if (result != 0x3F0) break;
		// Use a null queue after consuming an event only if shutdown has not started yet.
		result = dequeue(&sentinel);
		if (result == 0 && sentinel) destroy(sentinel);
		if (result == 0x3F4) { stopping = true; break; }
		Sleep(1);
	}
	void* request = nullptr;
	create(&request);
	int pending = 0x12345678;
	int rejected = request ? issue(request, &pending) : -2;
	if (request && rejected != 0) destroy(request);
	bool draining = enteredOk && stopping && WaitForSingleObject(shutdownDone, 0) == WAIT_TIMEOUT &&
		initialize(settings.data(), settings.size()) == -1 && rejected == 0x3F4 && pending == 0x12345678;
	SetEvent(release);
	producer.join();
	shutdown.join();
	bool completed = enqueueResult.load() == 0 && shutdownResult.load() == 0 && state.calls.load() == 1 &&
		!state.waitFailed.load() && queueCount() == 0 && WaitForSingleObject(shutdownDone, 0) == WAIT_OBJECT_0;
	std::printf("%s: duplicate initialization preserves an active queue\n", duplicateOk ? "PASS" : "FAIL");
	std::printf("%s: shutdown rejects new work and waits for active notification\n", draining && completed ? "PASS" : "FAIL");
	if (!duplicateOk) ++failures;
	if (!(draining && completed)) ++failures;
	ReentrantCallback reentrant{uninitialize, dequeue, destroy};
	writePointer(settings.data(), 0x180, &reentrant);
	writePointer(settings.data(), 0x190, reinterpret_cast<void*>(reentrantNotify));
	bool reentrantOk = initialize(settings.data(), settings.size()) == 0;
	void* second = nullptr;
	if (reentrantOk) create(&second);
	int count = -1;
	if (!second || issue(second, &count) != 0) {
		if (second) destroy(second);
		reentrantOk = false;
	} else {
		waitDrained();
		reentrantOk = reentrant.shutdownResult == -1 && reentrant.dequeueResult == 0 && count == 1 && queueCount() == 0;
	}
	int finalShutdown = uninitialize();
	reentrantOk = reentrantOk && finalShutdown == 0;
	std::printf("%s: callback can dequeue but cannot shut down recursively\n", reentrantOk ? "PASS" : "FAIL");
	if (!reentrantOk) ++failures;
	CloseHandle(entered); CloseHandle(release); CloseHandle(shutdownDone);
	FreeLibrary(library);
	return failures ? 1 : 0;
}
