// Synthetic Opus across the isolated stub DLL's test-only relay interface.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "capture.h"
#include "receiver.h"
#include "stub_receiver.h"
#include "..\relay\server.h"
#include "..\relay\session.h"
#include "..\stub_sdk\relay_media_api.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {
using namespace voice_relay;
namespace va = voice_audio;

template <typename T> T resolve(HMODULE library, const char* name) {
	FARPROC address = GetProcAddress(library, name);
	if (!address) std::fprintf(stderr, "missing export: %s\n", name);
	return reinterpret_cast<T>(address);
}

struct Stub {
	using Config = int (*)(void*, unsigned int);
	using Initialize = int (*)(const void*, std::size_t);
	using Connect = int (*)(unsigned short);
	using Join = int (*)(const char*);
	using Send = int (*)(const unsigned char*, unsigned int);
	using Tick = int (*)(long);
	using Pop = int (*)(unsigned int*, std::uint64_t*, unsigned char*, unsigned int*);
	using Generation = std::uint64_t (*)();
	using Dequeue = int (*)(void**);
	using Destroy = void (*)(void*);
	using State = int (*)();
	using Error = const char* (*)();
	using Close = void (*)();
	using Uninitialize = int (*)();
	HMODULE library = nullptr;
	Config config = nullptr;
	Initialize initialize = nullptr;
	Connect connect = nullptr;
	Join join = nullptr;
	Send send = nullptr;
	Tick tick = nullptr;
	Pop pop = nullptr;
	Generation generation = nullptr;
	Dequeue dequeue = nullptr;
	Destroy destroy = nullptr;
	State state = nullptr;
	Error error = nullptr;
	Close close = nullptr;
	Uninitialize uninitialize = nullptr;
	bool initialized = false;
	~Stub() {
		if (library) {
			if (close) close();
			if (initialized && uninitialize && uninitialize() != 0)
				std::fprintf(stderr, "stub cleanup failed\n");
			FreeLibrary(library);
		}
	}
	bool load(const wchar_t* path) {
		library = LoadLibraryExW(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
		if (!library) { std::fprintf(stderr, "LoadLibrary failed: %lu\n", GetLastError()); return false; }
		config = resolve<Config>(library, "vx_get_default_config3");
		initialize = resolve<Initialize>(library, "vx_initialize3");
		connect = resolve<Connect>(library, "vx_stub_relay_connect");
		join = resolve<Join>(library, "vx_stub_relay_join");
		send = resolve<Send>(library, "vx_stub_relay_send_audio");
		tick = resolve<Tick>(library, "vx_stub_relay_tick");
		pop = resolve<Pop>(library, "vx_stub_relay_pop_media");
		generation = resolve<Generation>(library, "vx_stub_relay_media_generation");
		dequeue = resolve<Dequeue>(library, "vx_get_message");
		destroy = resolve<Destroy>(library, "vx_destroy_message");
		state = resolve<State>(library, "vx_stub_relay_state");
		error = resolve<Error>(library, "vx_stub_relay_error");
		close = resolve<Close>(library, "vx_stub_relay_close");
		uninitialize = resolve<Uninitialize>(library, "vx_uninitialize");
		return config && initialize && connect && join && send && tick && pop && generation && dequeue && destroy && state && error && close && uninitialize;
	}
};

bool pump(Server& server, Session& peer, Stub& stub, std::string& error) {
	if (!server.tick(1, error) || !peer.tick(1, error)) return false;
	if (stub.tick(1) != 0) { error = std::string("stub tick: ") + stub.error(); return false; }
	return true;
}

std::vector<std::int16_t> signal(int frame, double f1, double f2) {
	std::vector<std::int16_t> pcm(va::samples_per_frame);
	for (int i = 0; i < va::samples_per_frame; ++i) {
		double t = static_cast<double>(frame * va::samples_per_frame + i) / va::sample_rate;
		pcm[static_cast<std::size_t>(i)] = static_cast<std::int16_t>(
			8000 * std::sin(2.0 * 3.141592653589793 * f1 * t) + 4000 * std::sin(2.0 * 3.141592653589793 * f2 * t));
	}
	return pcm;
}

double correlation(const std::vector<std::int16_t>& source, const std::vector<std::int16_t>& decoded) {
	if (source.size() != decoded.size() || decoded.size() <= 1920) return 0;
	double best = 0;
	for (std::size_t delay = 0; delay <= 960; ++delay) {
		double dot = 0, x2 = 0, y2 = 0;
		for (std::size_t i = 1920; i < decoded.size(); ++i) {
			double x = source[i - delay], y = decoded[i];
			dot += x * y; x2 += x * x; y2 += y * y;
		}
		if (x2 > 0 && y2 > 0) best = (std::max)(best, dot / std::sqrt(x2 * y2));
	}
	return best;
}

bool encode(va::CaptureAccumulator& capture, va::Encoder& encoder, const std::vector<std::int16_t>& pcm,
	std::vector<std::uint8_t>& packet, std::string& error) {
	std::vector<std::int16_t> first(pcm.begin(), pcm.begin() + 317), second(pcm.begin() + 317, pcm.end());
	return capture.push(first, error) && capture.push(second, error) && capture.frame_count() == 1 &&
		capture.pending_samples() == 0 && capture.encode_next(encoder, packet, error);
}
}

int wmain(int argc, wchar_t** argv) {
	if (argc != 2) { std::fwprintf(stderr, L"Usage: stub_pipeline_test <absolute stub DLL path>\n"); return 2; }
	Stub stub;
	if (!stub.load(argv[1])) return 1;
	std::string error;
	std::array<unsigned char, 0x218> settings{};
	if (stub.config(settings.data(), static_cast<unsigned int>(settings.size())) != 0 ||
		stub.initialize(settings.data(), settings.size()) != 0) { std::fprintf(stderr, "stub initialization failed\n"); return 1; }
	stub.initialized = true;
	Server server;
	Session peer;
	va::Encoder stubEncoder, peerEncoder;
	va::CaptureAccumulator stubCapture, peerCapture;
	va::StubReceiver stubReceiver(stub.pop, stub.generation);
	va::Receiver peerReceiver;
	if (!server.start(0, error) || !stubEncoder.initialize(error) || !peerEncoder.initialize(error) ||
		stub.connect(server.port()) != 0 || !peer.connect_loopback(server.port(), error)) {
		std::fprintf(stderr, "setup failed: %s; stub: %s\n", error.c_str(), stub.error()); return 1;
	}
	bool connected = true;
	for (int i = 0; i < 1000 && connected &&
		(stub.state() != static_cast<int>(Client::State::connected) || peer.connection_state() != Client::State::connected); ++i)
		connected = pump(server, peer, stub, error);
	connected = connected && stub.state() == static_cast<int>(Client::State::connected) && peer.connection_state() == Client::State::connected;
	bool joined = connected && stub.join("opus") == 0 && peer.join("opus", error);
	bool stubJoined = false, peerJoined = false;
	for (int i = 0; i < 1000 && joined && !(stubJoined && peerJoined); ++i) {
		if (!pump(server, peer, stub, error)) { joined = false; break; }
		void* message = nullptr;
		if (stub.dequeue(&message) == 0 && message) {
			std::uint32_t kind = 0, subtype = 0, status = 0, code = 0;
			std::memcpy(&kind, message, sizeof(kind));
			std::memcpy(&subtype, static_cast<unsigned char*>(message) + 0x18, sizeof(subtype));
			std::memcpy(&status, static_cast<unsigned char*>(message) + 0x1C, sizeof(status));
			std::memcpy(&code, static_cast<unsigned char*>(message) + 0x20, sizeof(code));
			stubJoined = kind == 2 && subtype == 6 && status == 0 && code == 0;
			stub.destroy(message);
		}
		SessionEvent event;
		auto result = peer.next_event(event, error);
		if (result == Session::EventResult::error) { joined = false; break; }
		if (result == Session::EventResult::event)
			peerJoined = event.kind == SessionEvent::Kind::reply && event.command == protocol::join && event.status == protocol::Status::ok;
	}
	if (!joined || !stubJoined || !peerJoined) { std::fprintf(stderr, "join failed: %s; stub: %s\n", error.c_str(), stub.error()); return 1; }
	std::vector<std::int16_t> stubSource, peerSource, stubOutput, peerOutput, pcm;
	std::uint64_t stubSender = 0, peerSender = 0;
	bool ok = true;
	for (int frame = 0; frame < 20 && ok; ++frame) {
		auto a = signal(frame, 440, 701), b = signal(frame, 337, 829);
		stubSource.insert(stubSource.end(), a.begin(), a.end());
		peerSource.insert(peerSource.end(), b.begin(), b.end());
		std::vector<std::uint8_t> aPacket, bPacket;
		ok = encode(stubCapture, stubEncoder, a, aPacket, error) && encode(peerCapture, peerEncoder, b, bPacket, error) &&
			stub.send(aPacket.data(), static_cast<unsigned int>(aPacket.size())) == 0 && peer.send_audio(bPacket, error);
		bool gotStub = false, gotPeer = false;
		for (int i = 0; i < 1000 && ok && !(gotStub && gotPeer); ++i) {
			if (!pump(server, peer, stub, error)) { ok = false; break; }
			if (!gotStub) {
				SessionEvent event;
				auto result = stubReceiver.next("opus", event, error);
				if (result == va::StubReceiver::Result::event) {
					ok = event.kind == SessionEvent::Kind::audio && event.sender != 0 &&
						(peerSender == 0 || peerSender == event.sender) && event.audio == bPacket && stubReceiver.render(pcm, error);
					if (ok) { peerSender = event.sender; stubOutput.insert(stubOutput.end(), pcm.begin(), pcm.end()); }
					gotStub = true;
				} else if (result == va::StubReceiver::Result::error) ok = false;
			}
			if (!gotPeer) {
				SessionEvent event;
				auto result = peer.next_event(event, error);
				if (result == Session::EventResult::error) ok = false;
				else if (result == Session::EventResult::event) {
					ok = event.kind == SessionEvent::Kind::audio && event.sender != 0 &&
						(stubSender == 0 || stubSender == event.sender) && event.audio == aPacket &&
						peerReceiver.handle(event, peer.channel(), error) && peerReceiver.render(pcm, error);
					if (ok) { stubSender = event.sender; peerOutput.insert(peerOutput.end(), pcm.begin(), pcm.end()); }
					gotPeer = true;
				}
			}
		}
		if (!gotStub || !gotPeer) { error = "audio delivery timed out"; ok = false; }
	}
	double aCorrelation = correlation(stubSource, peerOutput), bCorrelation = correlation(peerSource, stubOutput);
	bool waveform = ok && aCorrelation >= 0.85 && bCorrelation >= 0.85 && stubSender != peerSender;
	std::printf("%s: Opus across DLL bridge in both directions (%.3f, %.3f)\n", waveform ? "PASS" : "FAIL", aCorrelation, bCorrelation);
	std::vector<std::uint8_t> bufferedPacket;
	bool buffering = waveform && encode(peerCapture, peerEncoder, signal(20, 337, 829), bufferedPacket, error) &&
		peer.send_audio(bufferedPacket, error);
	va::Receiver closeReceiver;
	bool buffered = false;
	for (int i = 0; i < 1000 && buffering && !buffered; ++i) {
		if (!pump(server, peer, stub, error)) { buffering = false; break; }
		SessionEvent event;
		auto result = stubReceiver.next("opus", event, error);
		if (result == va::StubReceiver::Result::event) {
			buffered = event.kind == SessionEvent::Kind::audio && event.sender == peerSender && event.audio == bufferedPacket &&
				stubReceiver.queued_frames(event.sender) == 1 && closeReceiver.handle(event, "opus", error) &&
				closeReceiver.queued_frames(event.sender) == 1;
			if (!buffered) buffering = false;
		} else if (result == va::StubReceiver::Result::error) buffering = false;
	}
	bool left = buffering && buffered && peer.leave(error);
	bool departed = false;
	for (int i = 0; i < 1000 && left && !departed; ++i) {
		if (!pump(server, peer, stub, error)) { left = false; break; }
		SessionEvent event;
		auto result = stubReceiver.next("opus", event, error);
		if (result == va::StubReceiver::Result::event) {
			departed = event.kind == SessionEvent::Kind::sender_departed && event.sender == peerSender && event.audio.empty() &&
				stubReceiver.decoder_count() == 0 && stubReceiver.queued_frames(event.sender) == 0 &&
				stubReceiver.render(pcm, error) && pcm == std::vector<std::int16_t>(va::samples_per_frame, 0);
			if (!departed) left = false;
		} else if (result == va::StubReceiver::Result::error) left = false;
	}
	std::printf("%s: bridge departure clears buffered audio and decoder\n", left && departed ? "PASS" : "FAIL");
	auto beforeClose = stub.generation();
	stub.close();
	bool generationChanged = stub.generation() != beforeClose;
	if (generationChanged) closeReceiver.reset();
	bool reset = buffered && generationChanged && closeReceiver.decoder_count() == 0 &&
		closeReceiver.queued_frames(peerSender) == 0 && closeReceiver.render(pcm, error) &&
		pcm == std::vector<std::int16_t>(va::samples_per_frame, 0);
	std::printf("%s: bridge close signals decoder and playout reset\n", reset ? "PASS" : "FAIL");
	if (!waveform || !left || !departed || !reset) std::fprintf(stderr, "pipeline failure: %s; stub: %s\n", error.c_str(), stub.error());
	peer.close(); server.close();
	int shutdownResult = stub.uninitialize();
	stub.initialized = false;
	if (shutdownResult != 0) std::fprintf(stderr, "stub shutdown failed: %d\n", shutdownResult);
	return waveform && left && departed && reset && shutdownResult == 0 ? 0 : 1;
}
