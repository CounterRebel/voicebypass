// Experimental receive pipeline for ordered relay session events; no device access.
#pragma once

#include "..\relay\session.h"
#include "playout_queue.h"
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace voice_audio {

// Pass each session event in order with the channel observed after next_event.
// Calls must be serialized; reset explicitly on transport loss or local close.
class Receiver {
public:
	bool handle(const voice_relay::SessionEvent& event, std::string_view channel, std::string& error) {
		if (channel != channel_) {
			decoders_.clear();
			playout_.clear();
			if (channel.empty()) channel_.clear();
			else channel_.assign(channel.data(), channel.size());
		}
		switch (event.kind) {
		case voice_relay::SessionEvent::Kind::reply:
			return true;
		case voice_relay::SessionEvent::Kind::sender_departed:
			if (event.sender == 0) { error = "departure sender ID must be nonzero"; return false; }
			decoders_.remove(event.sender);
			playout_.remove(event.sender);
			return true;
		case voice_relay::SessionEvent::Kind::audio: {
			if (channel_.empty()) { error = "audio received without channel membership"; return false; }
			std::vector<std::int16_t> pcm;
			if (!decoders_.decode(event.sender, event.audio, pcm, error)) {
				playout_.remove(event.sender);
				return false;
			}
			return playout_.enqueue(event.sender, pcm, error);
		}
		}
		error = "unknown session event";
		return false;
	}

	bool render(std::vector<std::int16_t>& pcm, std::string& error) { return playout_.render(pcm, error); }
	void reset() { decoders_.clear(); playout_.clear(); channel_.clear(); }
	std::size_t decoder_count() const { return decoders_.size(); }
	std::size_t queued_frames(voice_relay::ClientId sender) const { return playout_.queued_frames(sender); }

private:
	DecoderBank decoders_;
	PlayoutQueue playout_;
	std::string channel_;
};

} // namespace voice_audio
