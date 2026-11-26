// Deterministic framing tests, including malformed and fragmented streams.
#include "framing.h"
#include <cstdio>
#include <vector>

namespace {
int failures = 0;
void check(bool condition, const char* text) {
	std::printf("%s: %s\n", condition ? "PASS" : "FAIL", text);
	if (!condition) ++failures;
}
}

int main() {
	using namespace voice_relay;
	std::vector<std::uint8_t> encoded;
	Frame source{0x42, {0, 1, 0xFE, 0xFF}};
	check(encode_frame(source, encoded) && encoded == std::vector<std::uint8_t>{0, 5, 0x42, 0, 1, 0xFE, 0xFF},
		"encode exact wire format");
	FrameDecoder decoder;
	Frame decoded{0x77, {9}};
	bool partial = true;
	for (std::size_t i = 0; i + 1 < encoded.size(); ++i) {
		partial = partial && decoder.push(encoded[i], decoded) == FrameStatus::incomplete &&
			decoded.type == 0x77 && decoded.payload == std::vector<std::uint8_t>{9};
	}
	check(partial && decoder.push(encoded.back(), decoded) == FrameStatus::complete &&
		decoded.type == source.type && decoded.payload == source.payload,
		"decode fragmented frame without modifying output early");
	Frame empty{0x10, {}};
	check(encode_frame(empty, encoded) && encoded == std::vector<std::uint8_t>{0, 1, 0x10},
		"encode empty payload");
	check(decoder.push(encoded[0], decoded) == FrameStatus::incomplete &&
		decoder.push(encoded[1], decoded) == FrameStatus::incomplete &&
		decoder.push(encoded[2], decoded) == FrameStatus::complete && decoded.type == 0x10 && decoded.payload.empty(),
		"decode next frame after completion");
	Frame maximum{0xFF, std::vector<std::uint8_t>(Routing::max_payload_length, 0xA5)};
	check(encode_frame(maximum, encoded) && encoded.size() == Routing::max_payload_length + 3 &&
		encoded[0] == 0x04 && encoded[1] == 0xB1, "encode maximum application length in big endian");
	FrameDecoder maximum_decoder;
	bool correct = true;
	for (std::size_t i = 0; i < encoded.size(); ++i) {
		auto status = maximum_decoder.push(encoded[i], decoded);
		correct = correct && status == (i + 1 == encoded.size() ? FrameStatus::complete : FrameStatus::incomplete);
	}
	check(correct && decoded.type == maximum.type && decoded.payload == maximum.payload, "decode maximum length");
	FrameDecoder all_lengths;
	bool lengths_ok = true;
	for (std::size_t length = 0; length <= Routing::max_payload_length; ++length) {
		Frame input{static_cast<std::uint8_t>(length), std::vector<std::uint8_t>(length, static_cast<std::uint8_t>(length >> 3))};
		if (!encode_frame(input, encoded)) { lengths_ok = false; break; }
		for (std::size_t i = 0; i < encoded.size(); ++i) {
			auto status = all_lengths.push(encoded[i], decoded);
			if (status != (i + 1 == encoded.size() ? FrameStatus::complete : FrameStatus::incomplete)) lengths_ok = false;
		}
		if (decoded.type != input.type || decoded.payload != input.payload) lengths_ok = false;
	}
	check(lengths_ok, "round-trip every supported payload length in a continuous stream");
	Frame oversized{1, std::vector<std::uint8_t>(Routing::max_payload_length + 1, 1)};
	std::vector<std::uint8_t> unchanged{4, 5};
	check(!encode_frame(oversized, unchanged) && unchanged == std::vector<std::uint8_t>{4, 5},
		"reject oversized encoding without changing output");
	FrameDecoder zero;
	decoded = {9, {7}};
	check(zero.push(0, decoded) == FrameStatus::incomplete &&
		zero.push(0, decoded) == FrameStatus::invalid_length &&
		zero.push(1, decoded) == FrameStatus::invalid_length && decoded.type == 9 && decoded.payload == std::vector<std::uint8_t>{7},
		"reject zero body and keep decoder failed");
	FrameDecoder too_large;
	const std::size_t invalid_body = max_frame_body + 1;
	check(too_large.push(static_cast<std::uint8_t>(invalid_body >> 8), decoded) == FrameStatus::incomplete &&
		too_large.push(static_cast<std::uint8_t>(invalid_body), decoded) == FrameStatus::invalid_length &&
		too_large.push(0, decoded) == FrameStatus::invalid_length,
		"reject oversized wire body and keep decoder failed");
	return failures ? 1 : 0;
}
