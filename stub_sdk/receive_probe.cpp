// Standalone diagnostic tool: injects one short synthetic tone into a relay
// channel so the real UT4 session's receive path (decode + playout queue +
// WASAPI render) can be observed independently of needing a second human
// player in the channel. Not part of the shipped DLL; built and run
// manually for this one diagnostic.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "..\relay\session.h"
#include "..\audio\codec.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <thread>
#include <chrono>

int main(int argc, char** argv) {
	if (argc != 3) {
		std::fprintf(stderr, "usage: receive_probe <host> <port> (VIVOX_RELAY_KEY must be set)\n");
		return 2;
	}
	std::string host = argv[1];
	unsigned short port = static_cast<unsigned short>(std::strtoul(argv[2], nullptr, 10));

	WSADATA wsaData;
	if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
		std::fprintf(stderr, "WSAStartup failed\n");
		return 1;
	}

	voice_relay::Session session;
	std::string error;
	if (!session.connect(host, port, error)) {
		std::fprintf(stderr, "connect failed: %s\n", error.c_str());
		return 1;
	}
	auto state_name = [](voice_relay::Client::State s) {
		switch (s) {
		case voice_relay::Client::State::disconnected: return "disconnected";
		case voice_relay::Client::State::connecting: return "connecting";
		case voice_relay::Client::State::authenticating: return "authenticating";
		case voice_relay::Client::State::connected: return "connected";
		default: return "unknown";
		}
	};
	voice_relay::Client::State lastState = session.connection_state();
	std::printf("initial state: %s\n", state_name(lastState));
	for (int i = 0; i < 1000 && session.connection_state() != voice_relay::Client::State::connected &&
		session.connection_state() != voice_relay::Client::State::disconnected; ++i) {
		if (!session.tick(10, error)) { std::fprintf(stderr, "connect-tick failed: %s\n", error.c_str()); return 1; }
		if (session.connection_state() != lastState) {
			lastState = session.connection_state();
			std::printf("state -> %s (iter=%d)\n", state_name(lastState), i);
		}
	}
	if (session.connection_state() != voice_relay::Client::State::connected) {
		std::fprintf(stderr, "did not reach connected state (final=%s, error='%s')\n", state_name(session.connection_state()), error.c_str());
		return 1;
	}
	std::printf("connected to relay\n");

	if (!session.join("S3", error)) {
		std::fprintf(stderr, "join failed: %s\n", error.c_str());
		return 1;
	}
	for (int i = 0; i < 300 && session.command_pending(); ++i) {
		if (!session.tick(10, error)) { std::fprintf(stderr, "join-tick failed: %s\n", error.c_str()); return 1; }
		voice_relay::SessionEvent event;
		voice_relay::Session::EventResult result;
		while ((result = session.next_event(event, error)) == voice_relay::Session::EventResult::event) {}
		if (result == voice_relay::Session::EventResult::error) { std::fprintf(stderr, "join-drain failed: %s\n", error.c_str()); return 1; }
	}
	if (session.channel() != "S3") {
		std::fprintf(stderr, "relay did not confirm channel membership (channel='%s')\n", session.channel().c_str());
		return 1;
	}
	std::printf("joined channel S3\n");

	voice_audio::Encoder encoder;
	if (!encoder.initialize(error)) {
		std::fprintf(stderr, "encoder init failed: %s\n", error.c_str());
		return 1;
	}

	// 3 seconds of a 440 Hz tone, 20 ms frames (960 samples @ 48kHz mono).
	const int totalFrames = 150;
	double phase = 0.0;
	const double freq = 440.0;
	const double sampleRate = 48000.0;
	int sent = 0;
	for (int f = 0; f < totalFrames; ++f) {
		std::vector<std::int16_t> pcm(voice_audio::samples_per_frame);
		for (auto& sample : pcm) {
			sample = static_cast<std::int16_t>(std::sin(phase) * 12000.0);
			phase += 2.0 * 3.14159265358979 * freq / sampleRate;
		}
		std::vector<std::uint8_t> packet;
		if (!encoder.encode(pcm, packet, error)) {
			std::fprintf(stderr, "encode failed: %s\n", error.c_str());
			break;
		}
		if (session.send_audio(packet, error)) ++sent;
		else std::fprintf(stderr, "send_audio failed (frame %d): %s\n", f, error.c_str());
		session.tick(0, error);
		voice_relay::SessionEvent event;
		voice_relay::Session::EventResult result;
		while ((result = session.next_event(event, error)) == voice_relay::Session::EventResult::event) {}
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
	}
	std::printf("sent %d/%d tone frames to channel S3\n", sent, totalFrames);

	session.close();
	WSACleanup();
	return 0;
}
