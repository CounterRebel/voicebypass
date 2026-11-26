// Caller-driven adapter for the isolated stub's test-only media FIFO; no device access.
#pragma once

#include "receiver.h"
#include "..\stub_sdk\relay_media_api.h"
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace voice_audio {

class StubReceiver {
public:
	using Pop = int (*)(unsigned int*, std::uint64_t*, unsigned char*, unsigned int*);
	using Generation = std::uint64_t (*)();
	enum class Result { event, empty, error };

	// The DLL must remain loaded, and bridge and receiver calls must be serialized.
	StubReceiver(Pop pop, Generation generation) : pop_(pop), generation_(generation) {
		if (generation_) observed_ = generation_();
	}

	// Channel must be the acknowledged local channel, not a pending join target.
	// The output is changed only for an event successfully handled by Receiver.
	Result next(std::string_view channel, voice_relay::SessionEvent& output, std::string& error) {
		if (!synchronize(error)) return Result::error;
		if (channel.empty()) { error = "relay channel is empty"; return Result::error; }
		std::array<unsigned char, max_packet_bytes> bytes{};
		unsigned int kind = 0, size = static_cast<unsigned int>(bytes.size());
		std::uint64_t sender = 0;
		int result = pop_(&kind, &sender, bytes.data(), &size);
		if (result == stub_sdk::relay_media_empty) return Result::empty;
		if (result != stub_sdk::relay_media_ok) {
			receiver_.reset();
			error = "relay media dequeue failed: " + std::to_string(result);
			return Result::error;
		}
		voice_relay::SessionEvent event;
		if (sender == 0 || size > bytes.size() ||
			(kind == stub_sdk::relay_audio && size == 0) ||
			(kind == stub_sdk::relay_sender_departed && size != 0) ||
			(kind != stub_sdk::relay_audio && kind != stub_sdk::relay_sender_departed)) {
			receiver_.reset(); error = "invalid relay media record"; return Result::error;
		}
		event.sender = sender;
		if (kind == stub_sdk::relay_audio) {
			event.kind = voice_relay::SessionEvent::Kind::audio;
			event.audio.assign(bytes.begin(), bytes.begin() + size);
		} else event.kind = voice_relay::SessionEvent::Kind::sender_departed;
		if (!receiver_.handle(event, channel, error)) return Result::error;
		output = std::move(event);
		return Result::event;
	}

	bool render(std::vector<std::int16_t>& pcm, std::string& error) {
		return synchronize(error) && receiver_.render(pcm, error);
	}
	std::size_t decoder_count() const { return receiver_.decoder_count(); }
	std::size_t queued_frames(std::uint64_t sender) const { return receiver_.queued_frames(sender); }

private:
	bool synchronize(std::string& error) {
		if (!pop_ || !generation_) { error = "relay media callbacks are null"; return false; }
		auto current = generation_();
		if (current != observed_) { receiver_.reset(); observed_ = current; }
		return true;
	}
	Pop pop_;
	Generation generation_;
	std::uint64_t observed_ = 0;
	Receiver receiver_;
};

} // namespace voice_audio
