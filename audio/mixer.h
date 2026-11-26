// Stateless, bounded PCM frame mixing for the isolated voice experiment.
#pragma once

#include "decoder_bank.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace voice_audio {

// Inputs must represent the same playback interval; this function does no scheduling.
inline bool mix_frames(const std::vector<std::vector<std::int16_t>>& inputs,
	std::vector<std::int16_t>& output, std::string& error) {
	if (inputs.size() > DecoderBank::max_senders) { error = "too many audio frames to mix"; return false; }
	for (const auto& frame : inputs) {
		if (frame.size() != samples_per_frame) { error = "expected 960 mono PCM samples per frame"; return false; }
	}
	std::array<std::int32_t, samples_per_frame> sum{};
	for (const auto& frame : inputs)
		for (std::size_t i = 0; i < sum.size(); ++i) sum[i] += frame[i];
	std::vector<std::int16_t> mixed;
	mixed.reserve(sum.size());
	for (std::int32_t sample : sum) {
		sample = std::clamp(sample, static_cast<std::int32_t>((std::numeric_limits<std::int16_t>::min)()),
			static_cast<std::int32_t>((std::numeric_limits<std::int16_t>::max)()));
		mixed.push_back(static_cast<std::int16_t>(sample));
	}
	output = std::move(mixed);
	return true;
}

} // namespace voice_audio
