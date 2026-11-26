// Deterministic caller-clocked playout queue, mixing and limit tests.
#include "..\relay\session.h"
#include "playout_queue.h"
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
	PlayoutQueue queue;
	std::string error;
	Samples output{123};
	check(queue.render(output, error) && output == frame(0) && queue.sender_count() == 0, "empty interval produces silence");
	check(!queue.enqueue(0, frame(1), error) && !error.empty() &&
		!queue.enqueue(1, Samples(959), error) && !error.empty() && queue.sender_count() == 0,
		"invalid sender and frame do not allocate a queue");
	bool queued = queue.enqueue(1, frame(100), error) && queue.enqueue(1, frame(200), error) &&
		queue.enqueue(2, frame(300), error);
	check(queued && queue.sender_count() == 2 && queue.queued_frames(1) == 2 && queue.queued_frames(2) == 1,
		"frames queued independently by sender");
	check(queued && queue.render(output, error) && output == frame(400) && queue.sender_count() == 1 &&
		queue.queued_frames(1) == 1 && queue.queued_frames(2) == 0, "first interval mixes one frame per sender");
	check(queue.render(output, error) && output == frame(200) && queue.sender_count() == 0 &&
		queue.render(output, error) && output == frame(0), "later frames preserve FIFO and empty queues are removed");
	bool filled = true;
	for (std::size_t i = 0; i < PlayoutQueue::max_frames_per_sender; ++i)
		filled = queue.enqueue(1, frame(static_cast<std::int16_t>(i + 1)), error) && filled;
	check(filled && !queue.enqueue(1, frame(9), error) && !error.empty() &&
		queue.queued_frames(1) == PlayoutQueue::max_frames_per_sender, "per-sender overflow rejects newest frame");
	bool fifo = filled;
	for (std::size_t i = 0; i < PlayoutQueue::max_frames_per_sender; ++i)
		fifo = queue.render(output, error) && output == frame(static_cast<std::int16_t>(i + 1)) && fifo;
	check(fifo && queue.queued_frames(1) == 0, "overflow leaves queued FIFO intact");
	filled = true;
	for (std::size_t i = 1; i <= PlayoutQueue::max_senders; ++i)
		filled = queue.enqueue(static_cast<voice_relay::ClientId>(i), frame(1), error) && filled;
	check(filled && !queue.enqueue(PlayoutQueue::max_senders + 1, frame(1), error) && !error.empty() &&
		queue.sender_count() == PlayoutQueue::max_senders, "sender capacity rejects new sender");
	check(filled && queue.enqueue(1, frame(2), error) && queue.remove(2) && !queue.remove(2) &&
		queue.enqueue(PlayoutQueue::max_senders + 1, frame(3), error), "existing sender remains usable and removal frees capacity");
	check(queue.render(output, error) && output == frame(66) && queue.queued_frames(1) == 1 &&
		queue.sender_count() == 1, "capacity mix consumes only one frame per sender");
	check(queue.enqueue(2, frame(9), error) && queue.enqueue(2, frame(10), error) && queue.remove(2) &&
		queue.queued_frames(2) == 0 && queue.render(output, error) && output == frame(2),
		"removing departed sender discards only its queued audio");
	check(queue.enqueue(1, frame(2), error), "queue accepts new frame after draining");
	queue.clear();
	check(queue.sender_count() == 0 && queue.render(output, error) && output == frame(0), "clear drops buffered audio");
	if (failures && !error.empty()) std::fprintf(stderr, "last error: %s\n", error.c_str());
	return failures ? 1 : 0;
}
