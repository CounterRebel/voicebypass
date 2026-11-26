// Synthetic PCM capture accumulator and loopback session send checks.
#include "capture.h"
#include "..\relay\session.h"
#include "..\relay\server.h"
#include <cstdio>
#include <string>
#include <vector>

namespace {
using namespace voice_audio;
using namespace voice_relay;
int failures = 0;
void check(bool value, const char* text) {
	std::printf("%s: %s\n", value ? "PASS" : "FAIL", text);
	if (!value) ++failures;
}
bool pump(Server& server, Session& a, Session& b, std::string& error) {
	return server.tick(1, error) && a.tick(1, error) && b.tick(1, error);
}
bool wait_event(Server& server, Session& a, Session& b, Session& target, SessionEvent& event, std::string& error) {
	for (int i = 0; i < 1000; ++i) {
		auto result = target.next_event(event, error);
		if (result == Session::EventResult::event) return true;
		if (result == Session::EventResult::error || !pump(server, a, b, error)) return false;
	}
	error = "event timed out";
	return false;
}
}

int main() {
	CaptureAccumulator capture;
	std::string error;
	std::vector<std::int16_t> frame(123), packet_output;
	check(!capture.pop(frame, error) && !error.empty() && capture.pending_samples() == 0 &&
		capture.frame_count() == 0, "empty accumulator cannot pop a frame");
	check(!capture.push({}, error) && !error.empty(), "empty capture chunk rejected");
	check(!capture.push(std::vector<std::int16_t>(CaptureAccumulator::max_input_samples + 1, 1), error) &&
		error == "capture chunk exceeds input limit", "oversized capture chunk rejected");
	std::vector<std::int16_t> chunk(959, 123);
	bool split = capture.push(chunk, error);
	check(split && capture.pending_samples() == 959 && capture.frame_count() == 0,
		"short chunk held without output frame");
	chunk.assign(2, -500);
	bool complete = split && capture.push(chunk, error);
	check(complete && capture.pending_samples() == 1 && capture.frame_count() == 1,
		"single additional sample completes exactly 960 PCM samples");
	std::vector<std::int16_t> first;
	check(complete && capture.pop(first, error) && first.size() == 960 && first[958] == 123 &&
		first[959] == -500 && capture.pending_samples() == 1 && capture.frame_count() == 0,
		"completed frame preserves chunk order and partial remainder");
	capture.clear();
	bool full = true;
	std::vector<std::int16_t> full_chunk(samples_per_frame, 777);
	for (std::size_t i = 0; i < CaptureAccumulator::max_pending_frames; ++i)
		full = capture.push(full_chunk, error) && full;
	check(full && capture.frame_count() == CaptureAccumulator::max_pending_frames,
		"capture queue accepts exactly bounded frame count");
	std::vector<std::int16_t> overflow_chunk = full_chunk;
	bool overflow = full && capture.push(overflow_chunk, error);
	check(!overflow && error == "capture frame queue is full" && capture.pending_samples() == 0 &&
		capture.frame_count() == CaptureAccumulator::max_pending_frames,
		"capture overflow does not discard queued frames");
	capture.clear();
	Encoder encoder;
	check(encoder.initialize(error), "initialize capture encoder");
	std::vector<std::uint8_t> packet;
	bool encoded = capture.push(full_chunk, error) && capture.encode_next(encoder, packet, error);
	check(encoded && !packet.empty() && packet.size() <= max_packet_bytes && capture.frame_count() == 0,
		"complete capture frame encodes to bounded Opus packet");

	Server server;
	Session sender, receiver;
	if (!server.start(0, error)) { std::fprintf(stderr, "server start: %s\n", error.c_str()); return 1; }
	bool connected = sender.connect_loopback(server.port(), error) && receiver.connect_loopback(server.port(), error);
	for (int i = 0; connected && i < 1000 &&
		(sender.connection_state() != Client::State::connected || receiver.connection_state() != Client::State::connected); ++i)
		connected = pump(server, sender, receiver, error);
	connected = connected && sender.connection_state() == Client::State::connected && receiver.connection_state() == Client::State::connected;
	SessionEvent join_sender, join_receiver;
	bool joined = connected && sender.join("capture", error) && receiver.join("capture", error) &&
		wait_event(server, sender, receiver, sender, join_sender, error) && wait_event(server, sender, receiver, receiver, join_receiver, error);
	bool sent = joined && sender.send_audio(packet, error);
	SessionEvent audio;
	bool routed = sent && wait_event(server, sender, receiver, receiver, audio, error);
	check(routed && audio.kind == SessionEvent::Kind::audio && audio.audio == packet,
		"captured synthetic Opus frame routes through loopback session");
	if (failures && !error.empty()) std::fprintf(stderr, "last error: %s\n", error.c_str());
	return failures ? 1 : 0;
}
