// End-to-end synthetic PCM through two Opus pipelines and an isolated loopback relay.
#include "capture.h"
#include "receiver.h"
#include "..\relay\server.h"
#include "..\relay\session.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace {
using namespace voice_relay;
namespace va = voice_audio;
namespace protocol = voice_relay::protocol;

struct Peer {
	Session session;
	va::CaptureAccumulator capture;
	va::Encoder encoder;
	va::Receiver receiver;
};

bool pump(Server& server, Peer& a, Peer& b, std::string& error) {
	return server.tick(1, error) && a.session.tick(1, error) && b.session.tick(1, error);
}

bool waitEvent(Server& server, Peer& a, Peer& b, Peer& target, SessionEvent& event, std::string& error) {
	for (int i = 0; i < 1000; ++i) {
		auto result = target.session.next_event(event, error);
		if (result == Session::EventResult::event) return target.receiver.handle(event, target.session.channel(), error);
		if (result == Session::EventResult::error || !pump(server, a, b, error)) return false;
	}
	error = "event timed out";
	return false;
}

bool captureAndSend(Peer& peer, const std::vector<std::int16_t>& frame, std::string& error) {
	std::vector<std::int16_t> first(frame.begin(), frame.begin() + 317);
	std::vector<std::int16_t> second(frame.begin() + 317, frame.end());
	std::vector<std::uint8_t> packet;
	return peer.capture.push(first, error) && peer.capture.push(second, error) &&
		peer.capture.frame_count() == 1 && peer.capture.pending_samples() == 0 &&
		peer.capture.encode_next(peer.encoder, packet, error) && peer.session.send_audio(packet, error);
}

std::vector<std::int16_t> signal(int frame, double f1, double f2) {
	std::vector<std::int16_t> samples(va::samples_per_frame);
	for (int i = 0; i < va::samples_per_frame; ++i) {
		double t = static_cast<double>(frame * va::samples_per_frame + i) / va::sample_rate;
		samples[static_cast<std::size_t>(i)] = static_cast<std::int16_t>(
			8000 * std::sin(2.0 * 3.141592653589793 * f1 * t) +
			4000 * std::sin(2.0 * 3.141592653589793 * f2 * t));
	}
	return samples;
}

double correlation(const std::vector<std::int16_t>& reference, const std::vector<std::int16_t>& output) {
	if (reference.size() != output.size() || output.size() <= 1920) return 0;
	double best = 0;
	for (std::size_t delay = 0; delay <= 960; ++delay) {
		double dot = 0, inputEnergy = 0, outputEnergy = 0;
		for (std::size_t i = 1920; i < output.size(); ++i) {
			double x = reference[i - delay], y = output[i];
			dot += x * y; inputEnergy += x * x; outputEnergy += y * y;
		}
		if (inputEnergy > 0 && outputEnergy > 0)
			best = (std::max)(best, dot / std::sqrt(inputEnergy * outputEnergy));
	}
	return best;
}

bool reply(const SessionEvent& event, std::uint8_t command) {
	return event.kind == SessionEvent::Kind::reply && event.command == command && event.status == protocol::Status::ok;
}
}

int main() {
	std::string error;
	Server server;
	Peer a, b;
	if (!server.start(0, error) || !a.encoder.initialize(error) || !b.encoder.initialize(error) ||
		!a.session.connect_loopback(server.port(), error) || !b.session.connect_loopback(server.port(), error)) {
		std::fprintf(stderr, "pipeline setup: %s\n", error.c_str()); return 1;
	}
	bool connected = true;
	for (int i = 0; i < 1000 && connected &&
		(a.session.connection_state() != Client::State::connected || b.session.connection_state() != Client::State::connected); ++i)
		connected = pump(server, a, b, error);
	connected = connected && a.session.connection_state() == Client::State::connected && b.session.connection_state() == Client::State::connected;
	SessionEvent eventA, eventB;
	bool joined = connected && a.session.join("pipeline", error) && b.session.join("pipeline", error) &&
		waitEvent(server, a, b, a, eventA, error) && reply(eventA, protocol::join) &&
		waitEvent(server, a, b, b, eventB, error) && reply(eventB, protocol::join);
	if (!joined) { std::fprintf(stderr, "pipeline join failed: %s\n", error.c_str()); return 1; }

	bool transferred = true;
	ClientId aId = 0, bId = 0;
	std::vector<std::int16_t> aReference, bReference, aOutput, bOutput, rendered;
	for (int frameIndex = 0; frameIndex < 20 && transferred; ++frameIndex) {
		auto sourceA = signal(frameIndex, 440, 701);
		auto sourceB = signal(frameIndex, 337, 829);
		aReference.insert(aReference.end(), sourceA.begin(), sourceA.end());
		bReference.insert(bReference.end(), sourceB.begin(), sourceB.end());
		transferred = captureAndSend(a, sourceA, error) && captureAndSend(b, sourceB, error) &&
			waitEvent(server, a, b, a, eventA, error) && eventA.kind == SessionEvent::Kind::audio &&
			eventA.sender != 0 && (bId == 0 || eventA.sender == bId) &&
			waitEvent(server, a, b, b, eventB, error) && eventB.kind == SessionEvent::Kind::audio &&
			eventB.sender != 0 && (aId == 0 || eventB.sender == aId) && eventA.sender != eventB.sender;
		if (!transferred) break;
		aId = eventB.sender; bId = eventA.sender;
		transferred = a.receiver.render(rendered, error) && rendered.size() == va::samples_per_frame;
		if (!transferred) break;
		aOutput.insert(aOutput.end(), rendered.begin(), rendered.end());
		transferred = b.receiver.render(rendered, error) && rendered.size() == va::samples_per_frame;
		if (!transferred) break;
		bOutput.insert(bOutput.end(), rendered.begin(), rendered.end());
	}
	double aCorrelation = correlation(aReference, bOutput);
	double bCorrelation = correlation(bReference, aOutput);
	bool waveformOk = transferred && aCorrelation >= 0.85 && bCorrelation >= 0.85;
	std::printf("%s: bidirectional chunked capture, relay, decode and playout (%.3f, %.3f)\n",
		waveformOk ? "PASS" : "FAIL", aCorrelation, bCorrelation);

	bool buffered = transferred && captureAndSend(a, signal(20, 440, 701), error) &&
		waitEvent(server, a, b, b, eventB, error) && eventB.kind == SessionEvent::Kind::audio &&
		eventB.sender == aId && b.receiver.queued_frames(aId) == 1;
	bool moved = buffered && a.session.join("other", error) &&
		waitEvent(server, a, b, a, eventA, error) && reply(eventA, protocol::join) &&
		waitEvent(server, a, b, b, eventB, error) && eventB.kind == SessionEvent::Kind::sender_departed &&
		eventB.sender == aId && b.receiver.decoder_count() == 0 && b.receiver.queued_frames(aId) == 0 &&
		a.receiver.decoder_count() == 0;
	bool silent = moved && b.receiver.render(rendered, error) && rendered == std::vector<std::int16_t>(va::samples_per_frame, 0);
	// The sender's leave reply follows its audio at the server. A subsequent reply
	// to b is an ordering barrier for any incorrectly routed audio on b's socket.
	bool isolated = silent && captureAndSend(a, signal(21, 440, 701), error) && a.session.leave(error) &&
		waitEvent(server, a, b, a, eventA, error) && reply(eventA, protocol::leave) &&
		b.session.join("pipeline", error) && waitEvent(server, a, b, b, eventB, error) && reply(eventB, protocol::join) &&
		b.receiver.render(rendered, error) && rendered == std::vector<std::int16_t>(va::samples_per_frame, 0);
	std::printf("%s: channel change clears old audio and isolates subsequent packets\n", isolated ? "PASS" : "FAIL");
	if ((!waveformOk || !isolated) && !error.empty()) std::fprintf(stderr, "pipeline error: %s\n", error.c_str());
	a.session.close(); b.session.close(); server.close();
	return waveformOk && isolated ? 0 : 1;
}
