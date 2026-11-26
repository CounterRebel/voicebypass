// Manual, real-hardware smoke test for stub_sdk/audio_bridge.h. Opens real
// capture/render devices and a real loopback TCP socket; not run under CTest
// (same reasoning as audio\wasapi_stream_test.cpp). Run directly:
//   stub_sdk\build-audio\vivox_audio_bridge_test.exe
#include "audio_bridge.h"
#include "..\relay\server.h"
#include <cstdio>
#include <thread>
#include <chrono>

#pragma comment(lib, "ws2_32.lib")

int main() {
	int failures = 0;
	auto check = [&](bool value, const char* text) {
		std::printf("%s: %s\n", value ? "PASS" : "FAIL", text);
		if (!value) ++failures;
	};

	voice_relay::Server server;
	std::string error;
	bool started = server.start(0, error);
	check(started, "in-process loopback relay server starts on an ephemeral port");
	if (!started) {
		std::printf("server.start failed: %s\n", error.c_str());
		return 1;
	}
	std::printf("relay server listening on 127.0.0.1:%u\n", server.port());

	std::atomic<bool> stopPump{false};
	std::thread pump([&] {
		std::string tickError;
		while (!stopPump.load()) {
			if (!server.tick(10, tickError)) break;
		}
	});

	stub_sdk::AudioBridge bridge;
	bridge.start("audio-bridge-test", server.port());

	bool becameActive = false;
	for (int i = 0; i < 300 && !becameActive; ++i) {
		becameActive = bridge.active();
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
	}
	check(becameActive, "bridge becomes active (capture+render+encoder opened, relay joined) within 6s");
	if (!becameActive) std::printf("bridge last_error: %s\n", bridge.last_error().c_str());

	if (becameActive) {
		std::this_thread::sleep_for(std::chrono::milliseconds(1000));
		check(bridge.active(), "bridge remains active after 1s of real capture/render pumping");

		// Push-to-talk gate: muting must not break the pump loop (capture
		// still drains, just without encoding/sending) and must be visible
		// back through muted().
		bridge.set_muted(true);
		check(bridge.muted(), "set_muted(true) is reflected by muted()");
		std::this_thread::sleep_for(std::chrono::milliseconds(300));
		check(bridge.active(), "bridge remains active while muted");

		bridge.set_muted(false);
		check(!bridge.muted(), "set_muted(false) is reflected by muted()");
		std::this_thread::sleep_for(std::chrono::milliseconds(300));
		check(bridge.active(), "bridge remains active after unmuting");
	}

	bridge.stop();
	check(!bridge.active(), "bridge reports inactive after stop()");

	stopPump.store(true);
	pump.join();
	server.close();

	std::printf("%s\n", failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
	return failures == 0 ? 0 : 1;
}
