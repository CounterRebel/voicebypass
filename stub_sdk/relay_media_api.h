// Test-only, serialized interface for opaque loopback relay media; not a Vivox ABI.
#pragma once
#include <cstdint>

namespace stub_sdk {
constexpr unsigned int relay_audio = 1;
constexpr unsigned int relay_sender_departed = 2;
constexpr int relay_media_ok = 0;
constexpr int relay_media_empty = 1;
constexpr int relay_media_buffer_too_small = 2;
constexpr int relay_media_invalid_argument = -1;
}

// size is buffer capacity on entry and payload length on success. A short or
// null audio buffer returns 2, writes only the required size, and keeps the event.
// A departure has no payload and can be consumed with a null buffer. Empty or
// invalid calls leave all outputs unchanged. Each event must be consumed once.
extern "C" int vx_stub_relay_pop_media(unsigned int* kind, std::uint64_t* sender,
	unsigned char* data, unsigned int* size);

// Compare after every tick (including failures) and close, before consuming or
// rendering media. A change means decoder and playout state must be reset.
// This counter is local to the loaded DLL, wraps modulo 2^64, and is not atomic.
extern "C" std::uint64_t vx_stub_relay_media_generation();
