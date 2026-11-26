// Deterministic 20 ms caller-clocked render primitive; no OS timer or audio device.
#pragma once

#include "playout_queue.h"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace voice_audio {

class RenderClock {
public:
	bool advance(PlayoutQueue& queue, std::vector<std::int16_t>& pcm, std::string& error) {
		if (!queue.render(pcm, error)) {
			pcm.assign(samples_per_frame, 0);
			return false;
		}
		++intervals_; elapsed_samples_ += samples_per_frame;
		pcm.resize(samples_per_frame);
		return true;
	}

	std::uint64_t intervals() const { return intervals_; }
	std::uint64_t elapsed_samples() const { return elapsed_samples_; }
	void reset() { intervals_ = 0; elapsed_samples_ = 0; }

private:
	std::uint64_t intervals_ = 0;
	std::uint64_t elapsed_samples_ = 0;
};

} // namespace voice_audio
