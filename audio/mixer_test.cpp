// Deterministic PCM mixer and synthesized multi-speaker Opus checks.
#include "..\relay\session.h"
#include "mixer.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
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
Samples constant(std::int16_t value) { return Samples(samples_per_frame, value); }
}

int main() {
	std::string error;
	Samples output{123};
	check(mix_frames({}, output, error) && output == constant(0), "no speakers produce one silent frame");
	Samples input = constant(-1234);
	input[0] = -32768; input[1] = 32767;
	check(mix_frames({input}, output, error) && output == input, "single speaker preserved exactly");
	Samples a = constant(1000), b = constant(-400);
	a[0] = 32767; b[0] = 1;
	a[1] = -32768; b[1] = -1;
	a[2] = 32767; b[2] = -32768;
	Samples expected = constant(600);
	expected[0] = 32767; expected[1] = -32768; expected[2] = -1;
	check(mix_frames({a, b}, output, error) && output == expected, "sum clamps at both signed limits and preserves cancellation");
	check(mix_frames({constant(30000), constant(30000), constant(-30000)}, output, error) && output == constant(30000) &&
		mix_frames({constant(-30000), constant(30000), constant(30000)}, output, error) && output == constant(30000),
		"clipping occurs only after complete order-independent summation");
	std::vector<Samples> max_frames(DecoderBank::max_senders, constant(-32768));
	check(mix_frames(max_frames, output, error) && output == constant(-32768), "maximum speakers saturate safely");
	max_frames.push_back(constant(1));
	output = {123};
	check(!mix_frames(max_frames, output, error) && !error.empty() && output == Samples{123}, "speaker limit rejects without changing output");
	check(!mix_frames({constant(1), Samples(959)}, output, error) && !error.empty() && output == Samples{123},
		"invalid frame size rejects without changing output");
	std::vector<Samples> alias{constant(100), constant(200)};
	check(mix_frames(alias, alias[0], error) && alias[0] == constant(300) && alias[1] == constant(200),
		"output may alias an input frame");

	Encoder encoder_a, encoder_b;
	DecoderBank bank;
	bool initialized = encoder_a.initialize(error) && encoder_b.initialize(error);
	check(initialized, "initialize two Opus encoders");
	if (initialized) {
		std::vector<std::uint8_t> packet_a, packet_b;
		Samples decoded_a, decoded_b;
		bool mixed = true;
		bool nonzero_a = false, nonzero_b = false;
		for (int frame = 0; frame < 20 && mixed; ++frame) {
			for (int i = 0; i < samples_per_frame; ++i) {
				double t = static_cast<double>(frame * samples_per_frame + i) / sample_rate;
				a[static_cast<std::size_t>(i)] = static_cast<std::int16_t>(7000 * std::sin(6.283185307179586 * 440 * t));
				b[static_cast<std::size_t>(i)] = static_cast<std::int16_t>(6000 * std::sin(6.283185307179586 * 733 * t));
			}
			mixed = encoder_a.encode(a, packet_a, error) && encoder_b.encode(b, packet_b, error) &&
				bank.decode(1, packet_a, decoded_a, error) && bank.decode(2, packet_b, decoded_b, error) &&
				mix_frames({decoded_a, decoded_b}, output, error) && output.size() == samples_per_frame;
			for (std::size_t i = 0; mixed && i < output.size(); ++i) {
				int sum = static_cast<int>(decoded_a[i]) + decoded_b[i];
				int expected_sample = std::clamp(sum, -32768, 32767);
				mixed = output[i] == expected_sample;
				nonzero_a = nonzero_a || decoded_a[i] != 0;
				nonzero_b = nonzero_b || decoded_b[i] != 0;
			}
		}
		check(mixed && nonzero_a && nonzero_b && bank.size() == 2,
			"20 synthesized Opus frames from two senders mix sample-for-sample");
	}
	if (failures && !error.empty()) std::fprintf(stderr, "last error: %s\n", error.c_str());
	return failures ? 1 : 0;
}
