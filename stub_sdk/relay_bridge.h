// Test-only bridge between the isolated SDK stub and loopback relay session.
#pragma once

#include "..\relay\session.h"
#include "relay_media_api.h"
#include <cstdint>
#include <cstring>
#include <deque>
#include <new>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace stub_sdk {

class RelayBridge {
public:
	static constexpr std::size_t max_media_events = 64;
	bool connect(std::uint16_t port, std::string& error) { return session_.connect_loopback(port, error); }
	bool join(const char* channel, std::string& error) {
		if (!channel) { error = "relay channel is null"; return false; }
		return session_.join(channel, error);
	}
	bool leave(std::string& error) { return session_.leave(error); }
	bool send(const std::uint8_t* data, std::uint32_t size, std::string& error) {
		if (!data || size == 0 || size > voice_relay::protocol::max_audio_length) {
			error = "relay audio is null, empty, or too large"; return false;
		}
		return session_.send_audio(std::vector<std::uint8_t>(data, data + size), error);
	}
	bool tick(long timeout_ms, std::string& error) {
		bool ok = session_.tick(timeout_ms, error);
		if (!ok && session_.connection_state() == voice_relay::Client::State::disconnected) reset_media();
		return ok;
	}

	voice_relay::Session::EventResult next_event(voice_relay::SessionEvent& event, std::string& error) {
		std::string previous = session_.channel();
		auto result = session_.next_event(event, error);
		if (result == voice_relay::Session::EventResult::error || previous != session_.channel()) reset_media();
		return result;
	}

	bool queue_media(voice_relay::SessionEvent&& event, std::string& error) {
		bool audio = event.kind == voice_relay::SessionEvent::Kind::audio;
		bool departure = event.kind == voice_relay::SessionEvent::Kind::sender_departed;
		if (event.sender == 0 || (!audio && !departure) ||
			(audio && (event.audio.empty() || event.audio.size() > voice_relay::protocol::max_audio_length)) ||
			(departure && !event.audio.empty())) {
			close(); error = "invalid relay media event; session closed"; return false;
		}
		if (media_.size() == max_media_events) {
			close();
			error = "relay media queue overflow; session closed";
			return false;
		}
		try {
			media_.push_back(std::move(event));
		} catch (const std::bad_alloc&) {
			close(); error = "relay media queue allocation failed; session closed"; return false;
		}
		return true;
	}

	int pop_media(unsigned int* kind, std::uint64_t* sender, unsigned char* data, unsigned int* size, std::string& error) {
		if (!kind || !sender || !size) { error = "relay media output pointer is null"; return relay_media_invalid_argument; }
		if (media_.empty()) return relay_media_empty;
		const auto& event = media_.front();
		unsigned int required = static_cast<unsigned int>(event.audio.size());
		if (*size < required || (required && !data)) { *size = required; return relay_media_buffer_too_small; }
		if (required) std::memcpy(data, event.audio.data(), required);
		*kind = event.kind == voice_relay::SessionEvent::Kind::audio ? relay_audio : relay_sender_departed;
		*sender = event.sender;
		*size = required;
		media_.pop_front();
		return relay_media_ok;
	}
	voice_relay::Client::State state() const { return session_.connection_state(); }
	std::string_view channel() const { return session_.channel(); }
	bool command_pending() const { return session_.command_pending(); }
	std::uint64_t media_generation() const { return media_generation_; }
	void close() { session_.close(); reset_media(); }

private:
	void reset_media() { media_.clear(); ++media_generation_; }
	voice_relay::Session session_;
	std::deque<voice_relay::SessionEvent> media_;
	std::uint64_t media_generation_ = 0;
};

} // namespace stub_sdk
