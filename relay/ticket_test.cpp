// Deterministic tests for the per-account relay ticket format (relay/ticket.h).
// No sockets, no clock reads: expiry is driven by an explicit unix_now value.
#include "ticket.h"
#include <cstdio>
#include <string>
#include <vector>

namespace {
using namespace voice_relay;
int failures = 0;

void check(bool value, const char* text) {
	std::printf("%s: %s\n", value ? "PASS" : "FAIL", text);
	if (!value) ++failures;
}

secure::Key test_key(std::uint8_t offset = 0) {
	secure::Key key{};
	for (std::size_t i = 0; i < key.size(); ++i) key[i] = static_cast<std::uint8_t>(i + offset);
	return key;
}

std::array<std::uint8_t, Ticket::account_id_size> test_account(std::uint8_t offset) {
	std::array<std::uint8_t, Ticket::account_id_size> account{};
	for (std::size_t i = 0; i < account.size(); ++i) account[i] = static_cast<std::uint8_t>(i + offset);
	return account;
}
}

int main() {
	const secure::Key key = test_key();
	const secure::Key wrong_key = test_key(1);
	Ticket ticket;
	ticket.account_id = test_account(5);
	ticket.expires_at_unix = 1000;

	std::vector<std::uint8_t> encoded;
	std::string error;
	check(issue_ticket(key, ticket, encoded, error) && encoded.size() == Ticket::encoded_size,
		"a ticket encodes to the expected fixed size");

	std::array<std::uint8_t, Ticket::account_id_size> recovered{};
	check(verify_ticket(key, encoded, 500, recovered, error) && recovered == ticket.account_id,
		"a valid, unexpired ticket verifies and returns the signed account id");

	check(!verify_ticket(key, encoded, 1000, recovered, error) && error == "ticket has expired",
		"a ticket at its exact expiry instant is rejected");
	check(!verify_ticket(key, encoded, 1001, recovered, error) && error == "ticket has expired",
		"an expired ticket is rejected");

	check(!verify_ticket(wrong_key, encoded, 500, recovered, error) && error == "ticket signature is invalid",
		"a ticket signed with a different key is rejected");

	std::vector<std::uint8_t> tampered = encoded;
	tampered[1] ^= 0x01; // flip a bit inside the signed account id
	check(!verify_ticket(key, tampered, 500, recovered, error) && error == "ticket signature is invalid",
		"tampering with the account id invalidates the signature");

	std::vector<std::uint8_t> tampered_expiry = encoded;
	tampered_expiry[1 + Ticket::account_id_size] ^= 0x01; // flip a bit inside the signed expiry
	check(!verify_ticket(key, tampered_expiry, 500, recovered, error) && error == "ticket signature is invalid",
		"tampering with the expiry invalidates the signature");

	std::vector<std::uint8_t> short_ticket(encoded.begin(), encoded.end() - 1);
	check(!verify_ticket(key, short_ticket, 500, recovered, error) && error == "ticket has the wrong length",
		"a truncated ticket is rejected before signature checking");

	std::vector<std::uint8_t> wrong_version = encoded;
	wrong_version[0] = 2;
	check(!verify_ticket(key, wrong_version, 500, recovered, error) && error == "unsupported ticket version",
		"an unsupported ticket version is rejected");

	Ticket other;
	other.account_id = test_account(9);
	other.expires_at_unix = 1000;
	std::vector<std::uint8_t> other_encoded;
	check(issue_ticket(key, other, other_encoded, error) &&
		verify_ticket(key, other_encoded, 500, recovered, error) && recovered == other.account_id,
		"a different account id round-trips independently");

	check(unix_time_now() > 1700000000ULL, "unix_time_now returns a plausible current epoch second count");

	return failures ? 1 : 0;
}
