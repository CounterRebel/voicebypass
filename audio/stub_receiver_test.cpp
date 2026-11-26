// Deterministic contract tests for the test-only stub media receiver adapter.
#include "stub_receiver.h"
#include <algorithm>
#include <cstdio>
#include <deque>
#include <string>
#include <vector>

namespace {
using namespace voice_audio;
using voice_relay::SessionEvent;
struct Record { unsigned int kind; std::uint64_t sender; std::vector<unsigned char> data; unsigned int reported_size; };
std::deque<Record> records;
std::uint64_t generation = 0;
int forced_result = 0;
int pop_calls = 0;
int pop(unsigned int* kind, std::uint64_t* sender, unsigned char* data, unsigned int* size) {
	++pop_calls;
	if (forced_result) return forced_result;
	if (records.empty()) return stub_sdk::relay_media_empty;
	auto record = records.front(); records.pop_front();
	*kind = record.kind; *sender = record.sender;
	std::copy(record.data.begin(), record.data.end(), data);
	*size = record.reported_size;
	return stub_sdk::relay_media_ok;
}
std::uint64_t get_generation() { return generation; }
int failures = 0;
void check(bool value, const char* text) {
	std::printf("%s: %s\n", value ? "PASS" : "FAIL", text);
	if (!value) ++failures;
}
}

int main() {
	std::string error;
	Encoder encoder;
	std::vector<std::uint8_t> packet;
	if (!encoder.initialize(error) || !encoder.encode(std::vector<std::int16_t>(samples_per_frame, 5000), packet, error)) {
		std::fprintf(stderr, "test encoder failed: %s\n", error.c_str()); return 1;
	}
	StubReceiver receiver(pop, get_generation);
	SessionEvent output;
	output.sender = 99;
	check(receiver.next("channel", output, error) == StubReceiver::Result::empty && output.sender == 99,
		"empty FIFO preserves event output");
	int previous_calls = pop_calls;
	check(receiver.next("", output, error) == StubReceiver::Result::error && pop_calls == previous_calls &&
		output.sender == 99 && error == "relay channel is empty", "empty channel rejected without consuming media");
	records.push_back({stub_sdk::relay_audio, 42, packet, static_cast<unsigned int>(packet.size())});
	check(receiver.next("channel", output, error) == StubReceiver::Result::event && output.sender == 42 &&
		output.kind == SessionEvent::Kind::audio && output.audio == packet && receiver.decoder_count() == 1 &&
		receiver.queued_frames(42) == 1, "audio is decoded and queued exactly once");
	++generation;
	std::vector<std::int16_t> pcm;
	check(receiver.render(pcm, error) && pcm == std::vector<std::int16_t>(samples_per_frame, 0) &&
		receiver.decoder_count() == 0 && receiver.queued_frames(42) == 0, "generation change clears audio before render");
	records.push_back({stub_sdk::relay_audio, 42, packet, static_cast<unsigned int>(packet.size())});
	check(receiver.next("channel", output, error) == StubReceiver::Result::event && receiver.queued_frames(42) == 1,
		"audio works after generation reset");
	++generation;
	records.push_back({stub_sdk::relay_audio, 42, packet, static_cast<unsigned int>(packet.size())});
	check(receiver.next("channel", output, error) == StubReceiver::Result::event && receiver.decoder_count() == 1 &&
		receiver.queued_frames(42) == 1, "generation change clears old audio before new media is decoded");
	records.push_back({stub_sdk::relay_sender_departed, 42, {}, 0});
	check(receiver.next("channel", output, error) == StubReceiver::Result::event &&
		output.kind == SessionEvent::Kind::sender_departed && receiver.decoder_count() == 0 && receiver.queued_frames(42) == 0,
		"departure removes sender decoder and queue");
	records.push_back({stub_sdk::relay_audio, 42, packet, static_cast<unsigned int>(packet.size())});
	check(receiver.next("channel", output, error) == StubReceiver::Result::event, "audio restored before error");
	forced_result = stub_sdk::relay_media_buffer_too_small;
	output.sender = 99;
	check(receiver.next("channel", output, error) == StubReceiver::Result::error && output.sender == 99 &&
		error == "relay media dequeue failed: 2" && receiver.decoder_count() == 0 && receiver.queued_frames(42) == 0,
		"dequeue error is surfaced and clears stale audio");
	forced_result = 0;
	records.push_back({stub_sdk::relay_audio, 42, packet, static_cast<unsigned int>(packet.size())});
	check(receiver.next("channel", output, error) == StubReceiver::Result::event, "audio restored before malformed record");
	records.push_back({stub_sdk::relay_audio, 42, {}, static_cast<unsigned int>(max_packet_bytes + 1)});
	output.sender = 99;
	check(receiver.next("channel", output, error) == StubReceiver::Result::error && output.sender == 99 &&
		error == "invalid relay media record" && receiver.decoder_count() == 0, "oversized record is rejected safely");
	records.push_back({stub_sdk::relay_sender_departed, 42, {1}, 1});
	check(receiver.next("channel", output, error) == StubReceiver::Result::error && error == "invalid relay media record",
		"departure payload is rejected");
	records.push_back({17, 42, {}, 0});
	check(receiver.next("channel", output, error) == StubReceiver::Result::error && error == "invalid relay media record",
		"unknown record kind is rejected");
	records.push_back({stub_sdk::relay_audio, 42, packet, static_cast<unsigned int>(packet.size())});
	check(receiver.next("channel", output, error) == StubReceiver::Result::event, "audio restored before codec error");
	records.push_back({stub_sdk::relay_audio, 42, {0}, 1});
	output.sender = 99;
	check(receiver.next("channel", output, error) == StubReceiver::Result::error && output.sender == 99 &&
		receiver.decoder_count() == 0 && receiver.queued_frames(42) == 0, "bad Opus clears affected sender and preserves output");
	StubReceiver missing(nullptr, get_generation);
	pcm.assign(1, 123);
	check(!missing.render(pcm, error) && error == "relay media callbacks are null" && pcm == std::vector<std::int16_t>{123},
		"missing callback fails explicitly without changing output");
	return failures ? 1 : 0;
}
