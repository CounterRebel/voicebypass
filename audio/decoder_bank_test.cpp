// Deterministic multi-sender Opus history and bounded lifecycle checks.
#include "decoder_bank.h"
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {
int failures = 0;
void check(bool value, const char* text) {
	std::printf("%s: %s\n", value ? "PASS" : "FAIL", text);
	if (!value) ++failures;
}
}

int main() {
	using namespace voice_audio;
	std::string error;
	Encoder a, b;
	Decoder reference_a, reference_b;
	bool initialized = a.initialize(error) && b.initialize(error) && reference_a.initialize(error) && reference_b.initialize(error);
	check(initialized, "initialize two independent encoder and decoder streams");
	if (!initialized) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
	DecoderBank bank;
	std::vector<std::int16_t> pcm_a(samples_per_frame), pcm_b(samples_per_frame), expected, actual{123};
	std::vector<std::uint8_t> packet_a, packet_b;
	check(!bank.decode(0, {1}, actual, error) && !error.empty() && bank.size() == 0 && actual == std::vector<std::int16_t>{123},
		"zero sender rejected without state or output change");
	check(!bank.decode(1, {}, actual, error) && !error.empty() && bank.size() == 0 && actual == std::vector<std::int16_t>{123},
		"invalid first packet does not create a decoder");
	bool independent = true;
	for (int frame = 0; frame < 20 && independent; ++frame) {
		for (int i = 0; i < samples_per_frame; ++i) {
			double t = static_cast<double>(frame * samples_per_frame + i) / sample_rate;
			pcm_a[static_cast<std::size_t>(i)] = static_cast<std::int16_t>(10000 * std::sin(6.283185307179586 * 440 * t));
			pcm_b[static_cast<std::size_t>(i)] = static_cast<std::int16_t>(9000 * std::sin(6.283185307179586 * 733 * t));
		}
		independent = a.encode(pcm_a, packet_a, error) && b.encode(pcm_b, packet_b, error) &&
			reference_a.decode(packet_a, expected, error) && bank.decode(1, packet_a, actual, error) && actual == expected &&
			reference_b.decode(packet_b, expected, error) && bank.decode(2, packet_b, actual, error) && actual == expected;
	}
	check(independent && bank.size() == 2, "interleaved senders match independent decoder histories");
	if (independent) {
		actual = {123};
		check(!bank.decode(1, {}, actual, error) && !error.empty() && actual == std::vector<std::int16_t>{123} && bank.size() == 1,
			"invalid packet removes only affected sender history");
		check(b.encode(pcm_b, packet_b, error) && reference_b.decode(packet_b, expected, error) &&
			bank.decode(2, packet_b, actual, error) && actual == expected,
			"other sender retains its decoder history after a failure");
		check(bank.remove(2) && !bank.remove(2) && bank.size() == 0, "explicit removal releases sender and reports absent sender");
		bool filled = true;
		for (std::size_t i = 1; i <= DecoderBank::max_senders; ++i)
			if (!bank.decode(static_cast<voice_relay::ClientId>(i), packet_a, actual, error)) { filled = false; break; }
		check(filled && bank.size() == DecoderBank::max_senders, "accept exactly the sender limit");
		actual = {123};
		check(filled && !bank.decode(DecoderBank::max_senders + 1, packet_a, actual, error) && !error.empty() &&
			bank.size() == DecoderBank::max_senders && actual == std::vector<std::int16_t>{123}, "capacity rejection preserves output and existing senders");
		check(filled && bank.decode(1, packet_a, actual, error) && bank.size() == DecoderBank::max_senders,
			"existing sender remains usable at capacity");
		check(filled && bank.remove(1) && bank.decode(DecoderBank::max_senders + 1, packet_a, actual, error) &&
			bank.size() == DecoderBank::max_senders, "removal frees capacity for a new sender");
		bank.clear();
		check(bank.size() == 0 && bank.decode(1, packet_a, actual, error) && bank.size() == 1, "clear resets bank and allows reuse");
		Decoder fresh;
		check(fresh.initialize(error) && fresh.decode(packet_a, expected, error) && expected == actual,
			"recreated sender starts with fresh decoder history");
	}
	if (failures && !error.empty()) std::fprintf(stderr, "last error: %s\n", error.c_str());
	return failures ? 1 : 0;
}
