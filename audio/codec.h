// Fixed-format Opus codec for isolated relay experiments, not yet connected to UT4.
#pragma once

#include <opus.h>
#include "..\relay\protocol.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace voice_audio {

constexpr int sample_rate = 48000;
constexpr int channels = 1;
constexpr int samples_per_frame = 960;
constexpr std::size_t max_packet_bytes = voice_relay::protocol::max_audio_length;

class Encoder {
public:
	Encoder() = default;
	Encoder(const Encoder&) = delete;
	Encoder& operator=(const Encoder&) = delete;
	~Encoder() { if (encoder_) opus_encoder_destroy(encoder_); }

	bool initialize(std::string& error) {
		if (encoder_) { error = "encoder already initialized"; return false; }
		int status = OPUS_OK;
		encoder_ = opus_encoder_create(sample_rate, channels, OPUS_APPLICATION_VOIP, &status);
		if (status != OPUS_OK || !encoder_) {
			if (encoder_) { opus_encoder_destroy(encoder_); encoder_ = nullptr; }
			error = std::string("Opus encoder creation failed: ") + opus_strerror(status);
			return false;
		}
		return true;
	}

	bool encode(const std::vector<std::int16_t>& pcm, std::vector<std::uint8_t>& packet, std::string& error) {
		if (!encoder_) { error = "encoder is not initialized"; return false; }
		if (pcm.size() != samples_per_frame) { error = "expected 960 mono PCM samples"; return false; }
		std::array<unsigned char, max_packet_bytes> bytes{};
		int count = opus_encode(encoder_, pcm.data(), samples_per_frame, bytes.data(), static_cast<opus_int32>(bytes.size()));
		if (count < 0) { error = std::string("Opus encoding failed: ") + opus_strerror(count); return false; }
		if (count == 0) { error = "Opus encoder returned an empty packet"; return false; }
		packet.assign(bytes.begin(), bytes.begin() + count);
		return true;
	}
private:
	OpusEncoder* encoder_ = nullptr;
};

// A decoder's history belongs to one sender; do not share it between senders.
class Decoder {
public:
	Decoder() = default;
	Decoder(const Decoder&) = delete;
	Decoder& operator=(const Decoder&) = delete;
	~Decoder() { if (decoder_) opus_decoder_destroy(decoder_); }

	bool initialize(std::string& error) {
		if (decoder_) { error = "decoder already initialized"; return false; }
		int status = OPUS_OK;
		decoder_ = opus_decoder_create(sample_rate, channels, &status);
		if (status != OPUS_OK || !decoder_) {
			if (decoder_) { opus_decoder_destroy(decoder_); decoder_ = nullptr; }
			error = std::string("Opus decoder creation failed: ") + opus_strerror(status);
			return false;
		}
		return true;
	}

	bool decode(const std::vector<std::uint8_t>& packet, std::vector<std::int16_t>& pcm, std::string& error) {
		if (!decoder_) { error = "decoder is not initialized"; return false; }
		if (packet.empty() || packet.size() > max_packet_bytes) { error = "Opus packet length out of range"; return false; }
		int samples = opus_packet_get_nb_samples(packet.data(), static_cast<opus_int32>(packet.size()), sample_rate);
		if (samples != samples_per_frame) { error = "Opus packet must contain exactly 20 ms of audio"; return false; }
		if (opus_packet_get_nb_channels(packet.data()) != channels) { error = "Opus packet must be mono"; return false; }
		std::array<opus_int16, samples_per_frame> decoded{};
		int count = opus_decode(decoder_, packet.data(), static_cast<opus_int32>(packet.size()), decoded.data(), samples_per_frame, 0);
		if (count < 0) { error = std::string("Opus decoding failed: ") + opus_strerror(count); return false; }
		if (count != samples_per_frame) { error = "unexpected Opus decoded frame length"; return false; }
		pcm.assign(decoded.begin(), decoded.end());
		return true;
	}
private:
	OpusDecoder* decoder_ = nullptr;
};

} // namespace voice_audio
