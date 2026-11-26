// Bounded binary framing for the relay transport.
#pragma once

#include "routing.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace voice_relay {

// Secure wire frames carry an 8-byte sequence and a 16-byte GCM tag around
// the original type and payload. Application frames remain limited to the
// routing limit; only the outer transport envelope may use the extra bytes.
constexpr std::size_t secure_wire_overhead = 24;
constexpr std::size_t max_wire_payload = Routing::max_payload_length + secure_wire_overhead + 1;
constexpr std::size_t max_frame_body = max_wire_payload + 1;

enum class FrameStatus { incomplete, complete, invalid_length };

struct Frame {
	std::uint8_t type = 0;
	std::vector<std::uint8_t> payload;
};

class FrameDecoder {
public:
	// After an invalid length the stream is unusable; the caller must close it.
	FrameStatus push(std::uint8_t byte, Frame& output) {
		if (failed_) return FrameStatus::invalid_length;
		if (header_bytes_ == 0) {
			body_length_ = static_cast<std::size_t>(byte) << 8;
			++header_bytes_;
			return FrameStatus::incomplete;
		}
		if (header_bytes_ == 1) {
			body_length_ |= byte;
			++header_bytes_;
			if (body_length_ == 0 || body_length_ > max_frame_body) {
				failed_ = true;
				return FrameStatus::invalid_length;
			}
			return FrameStatus::incomplete;
		}
		body_[received_++] = byte;
		if (received_ != body_length_) return FrameStatus::incomplete;
		output.type = body_[0];
		output.payload.assign(body_.begin() + 1, body_.begin() + body_length_);
		header_bytes_ = 0;
		received_ = 0;
		body_length_ = 0;
		return FrameStatus::complete;
	}

private:
	std::array<std::uint8_t, max_frame_body> body_{};
	std::size_t header_bytes_ = 0;
	std::size_t body_length_ = 0;
	std::size_t received_ = 0;
	bool failed_ = false;
};

inline bool encode_wire_frame(const Frame& frame, std::vector<std::uint8_t>& output) {
	if (frame.payload.size() > max_wire_payload) return false;
	const std::size_t body_length = frame.payload.size() + 1;
	std::vector<std::uint8_t> encoded;
	encoded.reserve(body_length + 2);
	encoded.push_back(static_cast<std::uint8_t>(body_length >> 8));
	encoded.push_back(static_cast<std::uint8_t>(body_length));
	encoded.push_back(frame.type);
	encoded.insert(encoded.end(), frame.payload.begin(), frame.payload.end());
	output = std::move(encoded);
	return true;
}

inline bool encode_frame(const Frame& frame, std::vector<std::uint8_t>& output) {
	if (frame.payload.size() > Routing::max_payload_length) return false;
	return encode_wire_frame(frame, output);
}

} // namespace voice_relay
