// Deterministic receive-pipeline lifecycle and Opus continuity tests.
#include "receiver.h"
#include <cstdio>
#include <string>
#include <vector>

namespace {
using namespace voice_audio;
using voice_relay::SessionEvent;
int failures = 0;
void check(bool value, const char* text) {
	std::printf("%s: %s\n", value ? "PASS" : "FAIL", text);
	if (!value) ++failures;
}
}

int main() {
	std::string error;
	Encoder encoder, other_encoder;
	Decoder reference;
	bool initialized = encoder.initialize(error) && other_encoder.initialize(error) && reference.initialize(error);
	check(initialized, "initialize codecs");
	if (!initialized) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
	Receiver receiver;
	SessionEvent audio;
	audio.kind = SessionEvent::Kind::audio;
	audio.sender = 1;
	std::vector<std::int16_t> pcm(samples_per_frame, 5000), expected, actual;
	bool encoded = encoder.encode(pcm, audio.audio, error);
	check(encoded && !receiver.handle(audio, {}, error) && !error.empty() && receiver.decoder_count() == 0,
		"audio without membership rejected");
	bool first = encoded && reference.decode(audio.audio, expected, error) && receiver.handle(audio, "red", error) &&
		receiver.decoder_count() == 1 && receiver.queued_frames(1) == 1 && receiver.render(actual, error);
	check(first && actual == expected, "received Opus frame decodes and renders");
	bool filled = first;
	std::vector<std::vector<std::int16_t>> expected_frames;
	for (std::size_t i = 0; filled && i < PlayoutQueue::max_frames_per_sender; ++i) {
		filled = encoder.encode(pcm, audio.audio, error) && reference.decode(audio.audio, expected, error) &&
			receiver.handle(audio, "red", error);
		if (filled) expected_frames.push_back(expected);
	}
	check(filled && receiver.queued_frames(1) == PlayoutQueue::max_frames_per_sender, "receiver buffers up to per-sender limit");
	bool overflow = filled && encoder.encode(pcm, audio.audio, error) && reference.decode(audio.audio, expected, error);
	check(overflow && !receiver.handle(audio, "red", error) && !error.empty() &&
		receiver.queued_frames(1) == PlayoutQueue::max_frames_per_sender, "overflow reports dropped decoded frame");
	bool drained = overflow;
	for (const auto& frame : expected_frames) drained = receiver.render(actual, error) && actual == frame && drained;
	bool continued = drained && encoder.encode(pcm, audio.audio, error) && reference.decode(audio.audio, expected, error) &&
		receiver.handle(audio, "red", error) && receiver.render(actual, error) && actual == expected;
	check(continued, "decoder continuity survives dropped output without retrying packet");
	bool queued = continued && encoder.encode(pcm, audio.audio, error) && receiver.handle(audio, "red", error);
	SessionEvent bad = audio;
	bad.audio.clear();
	check(queued && !receiver.handle(bad, "red", error) && !error.empty() && receiver.decoder_count() == 0 &&
		receiver.queued_frames(1) == 0 && receiver.render(actual, error) && actual == std::vector<std::int16_t>(samples_per_frame, 0),
		"invalid packet clears affected decoder and queued audio");
	SessionEvent second = audio;
	second.sender = 2;
	bool two = other_encoder.encode(pcm, second.audio, error) && receiver.handle(second, "red", error) &&
		encoder.encode(pcm, audio.audio, error) && receiver.handle(audio, "red", error);
	SessionEvent departure;
	departure.kind = SessionEvent::Kind::sender_departed;
	departure.sender = 1;
	check(two && receiver.handle(departure, "red", error) && receiver.decoder_count() == 1 &&
		receiver.queued_frames(1) == 0 && receiver.queued_frames(2) == 1,
		"departure drops only sender decoder and queued audio");
	SessionEvent reply;
	check(receiver.handle(reply, "red", error) && receiver.decoder_count() == 1 && receiver.queued_frames(2) == 1,
		"unchanged channel reply preserves state");
	check(receiver.handle(reply, "blue", error) && receiver.decoder_count() == 0 && receiver.queued_frames(2) == 0,
		"channel change clears old decoder and playout state");
	check(receiver.handle(second, "blue", error) && receiver.decoder_count() == 1 &&
		receiver.handle(reply, {}, error) && receiver.decoder_count() == 0 && receiver.queued_frames(2) == 0,
		"membership loss clears state");
	check(receiver.handle(second, "blue", error) && receiver.decoder_count() == 1, "receiver accepts audio after new channel");
	receiver.reset();
	check(receiver.decoder_count() == 0 && receiver.queued_frames(2) == 0 && receiver.render(actual, error) &&
		actual == std::vector<std::int16_t>(samples_per_frame, 0), "reset clears decoder and playout state");
	departure.sender = 0;
	check(!receiver.handle(departure, "blue", error) && !error.empty(), "invalid departure reported");
	if (failures && !error.empty()) std::fprintf(stderr, "last error: %s\n", error.c_str());
	return failures ? 1 : 0;
}
