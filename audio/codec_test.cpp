// Real Opus and loopback relay integration checks, using synthesized PCM only.
#include "receiver.h"
#include "..\relay\session.h"
#include "..\relay\server.h"
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {
using namespace voice_relay;
namespace p = voice_relay::protocol;
int failures = 0;
void check(bool value, const char* text) {
	std::printf("%s: %s\n", value ? "PASS" : "FAIL", text);
	if (!value) ++failures;
}
bool pump(Server& server, Session& a, Session& b, std::string& error) {
	return server.tick(1, error) && a.tick(1, error) && b.tick(1, error);
}
bool event(Server& server, Session& a, Session& b, Session& target, SessionEvent& output, std::string& error) {
	for (int i = 0; i < 1000; ++i) {
		auto result = target.next_event(output, error);
		if (result == Session::EventResult::event) return true;
		if (result == Session::EventResult::error || !pump(server, a, b, error)) return false;
	}
	error = "event timed out";
	return false;
}
}

int main() {
	voice_audio::Encoder encoder;
	voice_audio::Decoder decoder;
	std::string error;
	std::vector<std::int16_t> pcm(voice_audio::samples_per_frame);
	std::vector<std::uint8_t> packet{0xAB};
	std::vector<std::int16_t> output{123};
	check(!encoder.encode(pcm, packet, error) && packet == std::vector<std::uint8_t>{0xAB}, "uninitialized encoder rejects input without changing output");
	check(!decoder.decode({1}, output, error) && output == std::vector<std::int16_t>{123}, "uninitialized decoder rejects input without changing output");
	bool initialized = encoder.initialize(error) && decoder.initialize(error);
	check(initialized, "initialize real Opus encoder and decoder");
	if (!initialized) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
	check(!encoder.initialize(error) && !decoder.initialize(error), "duplicate initialization rejected");
	check(!encoder.encode({1}, packet, error) && packet == std::vector<std::uint8_t>{0xAB}, "incorrect PCM frame length rejected");
	check(!decoder.decode({}, output, error) && !decoder.decode(std::vector<std::uint8_t>(voice_audio::max_packet_bytes + 1), output, error) &&
		output == std::vector<std::int16_t>{123}, "invalid packet lengths rejected without changing output");
	int opus_error = OPUS_OK;
	OpusEncoder* short_encoder = opus_encoder_create(48000, 1, OPUS_APPLICATION_VOIP, &opus_error);
	std::vector<std::uint8_t> short_packet(voice_audio::max_packet_bytes);
	int short_size = short_encoder ? opus_encode(short_encoder, pcm.data(), 480, short_packet.data(), static_cast<opus_int32>(short_packet.size())) : -1;
	if (short_encoder) opus_encoder_destroy(short_encoder);
	if (short_size > 0) short_packet.resize(static_cast<std::size_t>(short_size));
	check(opus_error == OPUS_OK && short_size > 0 && !decoder.decode(short_packet, output, error) && output == std::vector<std::int16_t>{123},
		"10 ms Opus packet rejected without changing output");
	OpusEncoder* stereo_encoder = opus_encoder_create(48000, 2, OPUS_APPLICATION_AUDIO, &opus_error);
	std::vector<std::int16_t> stereo_pcm(1920, 1000);
	std::vector<std::uint8_t> stereo_packet(voice_audio::max_packet_bytes);
	int stereo_size = stereo_encoder ? opus_encode(stereo_encoder, stereo_pcm.data(), 960, stereo_packet.data(), static_cast<opus_int32>(stereo_packet.size())) : -1;
	if (stereo_encoder) opus_encoder_destroy(stereo_encoder);
	if (stereo_size > 0) stereo_packet.resize(static_cast<std::size_t>(stereo_size));
	check(opus_error == OPUS_OK && stereo_size > 0 && opus_packet_get_nb_channels(stereo_packet.data()) == 2 &&
		!decoder.decode(stereo_packet, output, error) && output == std::vector<std::int16_t>{123}, "stereo packet rejected");

	Server server;
	Session sender, receiver;
	if (!server.start(0, error)) { std::fprintf(stderr, "server start: %s\n", error.c_str()); return 1; }
	bool connected = sender.connect_loopback(server.port(), error) && receiver.connect_loopback(server.port(), error);
	for (int i = 0; connected && i < 1000 &&
		(sender.connection_state() != Client::State::connected || receiver.connection_state() != Client::State::connected); ++i)
		connected = pump(server, sender, receiver, error);
	connected = connected && sender.connection_state() == Client::State::connected && receiver.connection_state() == Client::State::connected;
	SessionEvent a, b;
	bool joined = connected && sender.join("audio", error) && receiver.join("audio", error) &&
		event(server, sender, receiver, sender, a, error) && event(server, sender, receiver, receiver, b, error) &&
		a.kind == SessionEvent::Kind::reply && a.status == p::Status::ok &&
		b.kind == SessionEvent::Kind::reply && b.status == p::Status::ok;
	check(joined, "sessions join local relay");
	bool routed = joined;
	voice_audio::Receiver audio_receiver;
	std::vector<std::int16_t> reference, reconstructed;
	ClientId sender_id = 0;
	for (int frame = 0; routed && frame < 20; ++frame) {
		for (int i = 0; i < voice_audio::samples_per_frame; ++i) {
			double time = static_cast<double>(frame * voice_audio::samples_per_frame + i) / voice_audio::sample_rate;
			pcm[static_cast<std::size_t>(i)] = static_cast<std::int16_t>(8000 * std::sin(2.0 * 3.141592653589793 * 440 * time) +
				4000 * std::sin(2.0 * 3.141592653589793 * 701 * time));
		}
		reference.insert(reference.end(), pcm.begin(), pcm.end());
		routed = encoder.encode(pcm, packet, error) && packet.size() <= voice_audio::max_packet_bytes &&
			sender.send_audio(packet, error) && event(server, sender, receiver, receiver, b, error) &&
			b.kind == SessionEvent::Kind::audio && b.audio == packet && b.sender != 0 &&
			(sender_id == 0 || sender_id == b.sender) && audio_receiver.handle(b, receiver.channel(), error) &&
			audio_receiver.render(output, error) && output.size() == voice_audio::samples_per_frame;
		if (routed) {
			sender_id = b.sender;
			reconstructed.insert(reconstructed.end(), output.begin(), output.end());
		}
	}
	check(routed, "20 encoded frames route, decode, and render 960 PCM samples each");
	// Search for codec delay before comparing the lossy output to the source signal.
	double best = 0;
	if (routed) for (std::size_t delay = 0; delay <= 960; ++delay) {
		double dot = 0, source_energy = 0, output_energy = 0;
		for (std::size_t i = 1920; i < reconstructed.size(); ++i) {
			double x = reference[i - delay], y = reconstructed[i];
			dot += x * y; source_energy += x * x; output_energy += y * y;
		}
		if (source_energy > 0 && output_energy > 0) {
			double correlation = dot / std::sqrt(source_energy * output_energy);
			if (correlation > best) best = correlation;
		}
	}
	std::printf("Best decoded signal correlation: %.3f\n", best);
	check(routed && best >= 0.85, "decoded audio matches the source waveform after codec delay");
	bool buffered = routed && encoder.encode(pcm, packet, error) && sender.send_audio(packet, error) &&
		event(server, sender, receiver, receiver, b, error) && b.kind == SessionEvent::Kind::audio &&
		audio_receiver.handle(b, receiver.channel(), error) && audio_receiver.queued_frames(sender_id) == 1;
	bool left = buffered && sender.leave(error) && event(server, sender, receiver, sender, a, error) &&
		event(server, sender, receiver, receiver, b, error);
	check(left && b.kind == SessionEvent::Kind::sender_departed && b.sender == sender_id &&
		audio_receiver.handle(b, receiver.channel(), error) && audio_receiver.decoder_count() == 0 &&
		audio_receiver.queued_frames(sender_id) == 0 && audio_receiver.render(output, error) &&
		output == std::vector<std::int16_t>(voice_audio::samples_per_frame, 0),
		"real departure discards buffered audio and sender decoder");
	if (failures && !error.empty()) std::fprintf(stderr, "last error: %s\n", error.c_str());
	return failures ? 1 : 0;
}
