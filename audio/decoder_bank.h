// Bounded per-sender Opus decoder histories for the experimental relay.
#pragma once

#include "codec.h"
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace voice_audio {

// The caller owns membership lifecycle and must serialize all calls.
class DecoderBank {
public:
	static constexpr std::size_t max_senders = voice_relay::Routing::max_clients;

	bool decode(voice_relay::ClientId sender, const std::vector<std::uint8_t>& packet,
		std::vector<std::int16_t>& pcm, std::string& error) {
		if (sender == 0) { error = "sender ID must be nonzero"; return false; }
		auto it = decoders_.find(sender);
		if (it != decoders_.end()) {
			if (it->second->decode(packet, pcm, error)) return true;
			// After an invalid packet, discard potentially altered codec history.
			decoders_.erase(it);
			return false;
		}
		if (decoders_.size() >= max_senders) { error = "decoder bank is full"; return false; }
		auto decoder = std::make_unique<Decoder>();
		if (!decoder->initialize(error) || !decoder->decode(packet, pcm, error)) return false;
		decoders_.emplace(sender, std::move(decoder));
		return true;
	}

	bool remove(voice_relay::ClientId sender) { return decoders_.erase(sender) != 0; }
	void clear() { decoders_.clear(); }
	std::size_t size() const { return decoders_.size(); }

private:
	std::map<voice_relay::ClientId, std::unique_ptr<Decoder>> decoders_;
};

} // namespace voice_audio
