// Bounded, caller-clocked FIFO for decoded relay audio; no device access.
#pragma once

#include "mixer.h"
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace voice_audio {

// The caller serializes access and advances one 20 ms interval per render call.
class PlayoutQueue {
public:
	static constexpr std::size_t max_senders = DecoderBank::max_senders;
	// 4 frames (80 ms) was found (2026-12-08 live test) to overflow almost
	// immediately under normal network jitter/bursting, which used to tear
	// down the entire bridge (see audio_bridge.h); now that overflow only
	// drops the newest frame instead of killing the session, a slightly
	// deeper buffer (200 ms) meaningfully reduces how often that happens
	// without adding perceptible voice latency.
	static constexpr std::size_t max_frames_per_sender = 10;

	bool enqueue(voice_relay::ClientId sender, const std::vector<std::int16_t>& frame, std::string& error) {
		if (sender == 0) { error = "sender ID must be nonzero"; return false; }
		if (frame.size() != samples_per_frame) { error = "expected 960 mono PCM samples"; return false; }
		auto it = queues_.find(sender);
		if (it == queues_.end()) {
			if (queues_.size() == max_senders) { error = "playout sender limit reached"; return false; }
			std::deque<std::vector<std::int16_t>> frames;
			frames.push_back(frame);
			queues_.emplace(sender, std::move(frames));
			return true;
		}
		if (it->second.size() == max_frames_per_sender) { error = "sender playout queue is full"; return false; }
		it->second.push_back(frame);
		return true;
	}

	bool render(std::vector<std::int16_t>& output, std::string& error) {
		std::vector<std::vector<std::int16_t>> frames;
		frames.reserve(queues_.size());
		for (const auto& entry : queues_) frames.push_back(entry.second.front());
		if (!mix_frames(frames, output, error)) return false;
		for (auto it = queues_.begin(); it != queues_.end();) {
			it->second.pop_front();
			if (it->second.empty()) it = queues_.erase(it);
			else ++it;
		}
		return true;
	}

	bool remove(voice_relay::ClientId sender) { return queues_.erase(sender) != 0; }
	void clear() { queues_.clear(); }
	std::size_t sender_count() const { return queues_.size(); }
	std::size_t queued_frames(voice_relay::ClientId sender) const {
		auto it = queues_.find(sender);
		return it == queues_.end() ? 0 : it->second.size();
	}

private:
	std::map<voice_relay::ClientId, std::deque<std::vector<std::int16_t>>> queues_;
};

} // namespace voice_audio
