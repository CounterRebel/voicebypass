// Deterministic 20 ms caller-clock behavior without OS or audio devices.
#include "clock.h"
#include <cstdio>
#include <string>
#include <vector>

namespace {
using namespace voice_audio;
using Samples = std::vector<std::int16_t>;
int failures = 0;
void check(bool value, const char* text) {
	std::printf("%s: %s\n", value ? "PASS" : "FAIL", text);
	if (!value) ++failures;
}
Samples frame(std::int16_t value) { return Samples(samples_per_frame, value); }
}

int main() {
	RenderClock clock;
	PlayoutQueue queue;
	std::string error;
	Samples pcm{123};
	check(clock.advance(queue, pcm, error) && pcm == frame(0) &&
		clock.intervals() == 1 && clock.elapsed_samples() == samples_per_frame,
		"first interval with no queued audio emits exactly 960 silence samples");
	check(clock.advance(queue, pcm, error) && pcm == frame(0) &&
		clock.intervals() == 2 && clock.elapsed_samples() == samples_per_frame * 2,
		"consecutive intervals remain 20 ms in sequence");
	bool queued = queue.enqueue(1, frame(100), error) && queue.enqueue(1, frame(200), error);
	check(queued && clock.advance(queue, pcm, error) && pcm == frame(100) &&
		clock.intervals() == 3 && clock.elapsed_samples() == samples_per_frame * 3,
		"queued sender frame is consumed on one interval");
	check(clock.advance(queue, pcm, error) && pcm == frame(200) && clock.intervals() == 4,
		"second queued frame is consumed on next interval");
	check(clock.advance(queue, pcm, error) && pcm == frame(0), "missing later frame emits silence");
	queue.clear();
	for (std::size_t i = 0; i < PlayoutQueue::max_senders; ++i)
		if (!queue.enqueue(static_cast<voice_relay::ClientId>(i + 1), frame(1), error)) check(false, "sender setup");
	bool overflowHandled = true;
	for (std::size_t i = 0; i < 3; ++i)
		overflowHandled = queue.enqueue(1, frame(9), error) && overflowHandled;
	bool fifthRejected = overflowHandled && !queue.enqueue(1, frame(9), error);
	// Queue overflow is an explicit enqueue error and is not corrected by the clock.
	check(fifthRejected && error == "sender playout queue is full",
		"clock does not synthesize or retry dropped frames");
	clock.reset();
	check(clock.intervals() == 0 && clock.elapsed_samples() == 0,
		"clock reset clears interval counters");
	check(queue.sender_count() == PlayoutQueue::max_senders &&
		clock.advance(queue, pcm, error) && pcm.size() == samples_per_frame,
		"clock advances and mixes all active sender queues at capacity");
	queue.clear();
	check(clock.advance(queue, pcm, error) && pcm == frame(0), "clear followed by advance emits silence");
	if (failures && !error.empty()) std::fprintf(stderr, "last error: %s\n", error.c_str());
	return failures ? 1 : 0;
}
