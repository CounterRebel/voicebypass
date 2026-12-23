// Core enrollment logic: turns a one-time exchange code (minted by the
// game's own already-logged-in OnlineSubsystemMcp identity) into a signed
// relay ticket, without ever seeing the player's password and without any
// change to UT4MasterServer. All network I/O is behind MasterClient so this
// logic is fully unit-testable (see enroll_test.cpp).
#pragma once

#include "master_client.h"
#include "text_util.h"
#include "../relay/ticket.h"
#include <cstdint>
#include <string>
#include <vector>

namespace ticket_service {

// ttl_seconds bounds how long the issued ticket is valid; now is caller
// supplied so tests can exercise it deterministically.
inline bool enroll_account(MasterClient& client, const voice_relay::secure::Key& ticket_key,
	const std::string& exchange_code, std::uint64_t ttl_seconds, std::uint64_t now,
	std::vector<std::uint8_t>& encoded_ticket, std::string& error,
	std::array<std::uint8_t, voice_relay::Ticket::account_id_size>* authenticated_account = nullptr) {
	if (exchange_code.empty() || exchange_code.size() > 256) {
		error = "exchange code is missing or implausibly long";
		return false;
	}
	std::string access_token;
	if (!client.redeem_exchange_code(exchange_code, access_token, error)) return false;
	std::string account_id_hex;
	if (!client.fetch_account_id(access_token, account_id_hex, error)) return false;

	voice_relay::Ticket ticket;
	if (!hex_decode(account_id_hex, ticket.account_id.data(), ticket.account_id.size())) {
		error = "master server returned an account id in an unexpected format";
		return false;
	}
	if (authenticated_account) *authenticated_account = ticket.account_id;
	if (ttl_seconds == 0 || now > UINT64_MAX - ttl_seconds) {
		error = "invalid ticket lifetime";
		return false;
	}
	ticket.expires_at_unix = now + ttl_seconds;
	return voice_relay::issue_ticket(ticket_key, ticket, encoded_ticket, error);
}

} // namespace ticket_service
