// Short-lived, per-account relay tickets.
//
// Why this exists: the relay's existing VIVOX_RELAY_KEY (secure_transport.h)
// only proves a connection holds the one shared secret every installed
// client has -- it never identifies *which* player is on the other end. A
// ticket closes that gap without depending on any change to UT4MasterServer:
// a separate, self-hosted issuing service authenticates the player against
// the master server's existing login/session API (unchanged), then signs a
// ticket naming their account and an expiry with a second, relay-only secret
// (VIVOX_TICKET_KEY) that is never shared with the plugin. The relay verifies
// that signature itself; it never has to call out to issue or check a ticket.
#pragma once

#include "secure_transport.h"
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace voice_relay {

struct Ticket {
	static constexpr std::uint8_t version = 1;
	static constexpr std::size_t account_id_size = 16;
	// version(1) + account_id(16) + expiry(8) + HMAC-SHA-256(32).
	static constexpr std::size_t encoded_size = 1 + account_id_size + 8 + 32;

	std::array<std::uint8_t, account_id_size> account_id{};
	std::uint64_t expires_at_unix = 0;
};

inline std::uint64_t unix_time_now() {
	return static_cast<std::uint64_t>(
		std::chrono::duration_cast<std::chrono::seconds>(
			std::chrono::system_clock::now().time_since_epoch())
			.count());
}

namespace detail {
inline void append_be64(std::vector<std::uint8_t>& bytes, std::uint64_t value) {
	for (int shift = 56; shift >= 0; shift -= 8)
		bytes.push_back(static_cast<std::uint8_t>(value >> shift));
}

inline std::uint64_t read_be64(const std::uint8_t* bytes) {
	std::uint64_t value = 0;
	for (std::size_t i = 0; i < 8; ++i) value = (value << 8) | bytes[i];
	return value;
}

inline std::vector<std::uint8_t> signed_data(const Ticket& ticket) {
	std::vector<std::uint8_t> data;
	data.reserve(1 + Ticket::account_id_size + 8);
	data.push_back(Ticket::version);
	data.insert(data.end(), ticket.account_id.begin(), ticket.account_id.end());
	append_be64(data, ticket.expires_at_unix);
	return data;
}
} // namespace detail

// Signs a ticket with the relay-only ticket key. Called by the separate
// ticket-issuing service, never by the relay or the game client.
inline bool issue_ticket(const secure::Key& ticket_key, const Ticket& ticket,
	std::vector<std::uint8_t>& encoded, std::string& error) {
	secure::Key mac{};
	std::vector<std::uint8_t> data = detail::signed_data(ticket);
	if (!secure::hmac_sha256(ticket_key, data, mac, error)) return false;
	encoded = std::move(data);
	encoded.insert(encoded.end(), mac.begin(), mac.end());
	return true;
}

// Verifies signature, version, and expiry; returns the embedded account id.
// unix_now is caller-supplied so tests can exercise expiry deterministically.
inline bool verify_ticket(const secure::Key& ticket_key, const std::vector<std::uint8_t>& encoded,
	std::uint64_t unix_now, std::array<std::uint8_t, Ticket::account_id_size>& account_id,
	std::string& error) {
	if (encoded.size() != Ticket::encoded_size) {
		error = "ticket has the wrong length";
		return false;
	}
	if (encoded[0] != Ticket::version) {
		error = "unsupported ticket version";
		return false;
	}
	Ticket candidate;
	std::copy_n(encoded.begin() + 1, Ticket::account_id_size, candidate.account_id.begin());
	candidate.expires_at_unix = detail::read_be64(encoded.data() + 1 + Ticket::account_id_size);

	secure::Key expected{};
	if (!secure::hmac_sha256(ticket_key, detail::signed_data(candidate), expected, error)) return false;
	const std::uint8_t* mac = encoded.data() + 1 + Ticket::account_id_size + 8;
	if (!secure::equal_constant_time(expected, mac, expected.size())) {
		error = "ticket signature is invalid";
		return false;
	}
	if (candidate.expires_at_unix <= unix_now) {
		error = "ticket has expired";
		return false;
	}
	account_id = candidate.account_id;
	return true;
}

} // namespace voice_relay
