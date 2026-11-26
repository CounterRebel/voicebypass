// Device-independent 20 ms PCM frame accumulator for later capture integration.
#pragma once

#include "codec.h"
#include <cstddef>
#include <cstdint>
#include <deque>
#include <utility>
#include <string>
#include <vector>

namespace voice_audio {

// Calls are serialized. The caller may feed arbitrary chunk sizes; pop emits 20 ms frames.
class CaptureAccumulator {
public:
	static constexpr std::size_t max_pending_frames = 8;
	static constexpr std::size_t max_input_samples = samples_per_frame * 16;

	bool push(const std::vector<std::int16_t>& pcm, std::string& error) {
		if (pcm.empty()) { error = "capture chunk is empty"; return false; }
		if (pcm.size() > max_input_samples) { error = "capture chunk exceeds input limit"; return false; }
		for (std::int16_t sample : pcm) pending_.push_back(sample);
		while (pending_.size() >= samples_per_frame) {
			if (frames_.size() == max_pending_frames) {
				pending_.clear();
				error = "capture frame queue is full";
				return false;
			}
			std::vector<std::int16_t> frame(pending_.begin(), pending_.begin() + samples_per_frame);
			pending_.erase(pending_.begin(), pending_.begin() + samples_per_frame);
			frames_.push_back(std::move(frame));
		}
		return true;
	}

	bool pop(std::vector<std::int16_t>& frame, std::string& error) {
		if (frames_.empty()) { error = "no complete capture frame"; return false; }
		frame = std::move(frames_.front());
		frames_.pop_front();
		return true;
	}

	bool encode_next(Encoder& encoder, std::vector<std::uint8_t>& packet, std::string& error) {
		std::vector<std::int16_t> frame;
		if (!pop(frame, error)) return false;
		if (!encoder.encode(frame, packet, error)) {
			// Pop is one-shot; encode failure does not return the frame to avoid duplicate output.
			return false;
		}
		return true;
	}

	void clear() { pending_.clear(); frames_.clear(); }
	std::size_t pending_samples() const { return pending_.size(); }
	std::size_t frame_count() const { return frames_.size(); }

private:
	std::vector<std::int16_t> pending_;
	std::deque<std::vector<std::int16_t>> frames_;
};

} // namespace voice_audio
