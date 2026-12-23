// Deterministic tests for ticket_service/enroll.h using a fake MasterClient
// (no network, no sockets): covers the happy path and every failure mode
// that must not result in a ticket being issued.
#include "enroll.h"
#include "master_client.h"
#include "text_util.h"
#include <cstdio>
#include <string>
#include <vector>

namespace {
int failures = 0;

void check(bool value, const char* text) {
	std::printf("%s: %s\n", value ? "PASS" : "FAIL", text);
	if (!value) ++failures;
}

voice_relay::secure::Key test_key() {
	voice_relay::secure::Key key{};
	for (std::size_t i = 0; i < key.size(); ++i) key[i] = static_cast<std::uint8_t>(i);
	return key;
}

class FakeMasterClient : public ticket_service::MasterClient {
public:
	bool redeem_result = true;
	bool verify_result = true;
	std::string access_token_out = "fake-access-token";
	std::string account_id_hex_out = "64bf8c6d81004e88823d577abe157373"; // 32 hex chars, matches EpicID format
	std::string redeem_error = "exchange code redemption failed";
	std::string verify_error = "token verification failed";
	std::string last_exchange_code;
	std::string last_access_token;

	bool redeem_exchange_code(const std::string& exchange_code, std::string& access_token,
		std::string& error) override {
		last_exchange_code = exchange_code;
		if (!redeem_result) { error = redeem_error; return false; }
		access_token = access_token_out;
		return true;
	}

	bool fetch_account_id(const std::string& access_token, std::string& account_id_hex,
		std::string& error) override {
		last_access_token = access_token;
		if (!verify_result) { error = verify_error; return false; }
		account_id_hex = account_id_hex_out;
		return true;
	}
};
}

int main() {
	using namespace ticket_service;
	const voice_relay::secure::Key key = test_key();

	{
		FakeMasterClient client;
		std::vector<std::uint8_t> encoded;
		std::array<std::uint8_t, voice_relay::Ticket::account_id_size> authenticated_account{};
		std::string error;
		check(enroll_account(client, key, "one-time-code", 3600, 1000, encoded, error,
			&authenticated_account) && encoded.size() == voice_relay::Ticket::encoded_size,
			"a valid exchange code produces a correctly sized ticket");
		check(client.last_exchange_code == "one-time-code", "the exact exchange code is forwarded to redemption");
		check(client.last_access_token == "fake-access-token", "the redeemed access token is used to fetch the account id");
		std::array<std::uint8_t, voice_relay::Ticket::account_id_size> expected_account{};
		hex_decode(client.account_id_hex_out, expected_account.data(), expected_account.size());
		check(authenticated_account == expected_account,
			"the ban-check identity is the account authenticated by the master server");

		std::array<std::uint8_t, voice_relay::Ticket::account_id_size> account_id{};
		std::string verify_error;
		check(voice_relay::verify_ticket(key, encoded, 1000, account_id, verify_error),
			"the issued ticket verifies against the same key right after issuance");
		check(!voice_relay::verify_ticket(key, encoded, 1000 + 3600, account_id, verify_error),
			"the issued ticket expires after its requested TTL");
	}
	{
		FakeMasterClient client;
		client.redeem_result = false;
		std::vector<std::uint8_t> encoded;
		std::string error;
		check(!enroll_account(client, key, "bad-code", 3600, 1000, encoded, error) && encoded.empty(),
			"a failed exchange-code redemption issues no ticket");
		check(error == client.redeem_error, "the redemption failure reason is propagated");
	}
	{
		FakeMasterClient client;
		client.verify_result = false;
		std::vector<std::uint8_t> encoded;
		std::string error;
		check(!enroll_account(client, key, "code", 3600, 1000, encoded, error) && encoded.empty(),
			"a failed account-id verification issues no ticket");
	}
	{
		FakeMasterClient client;
		client.account_id_hex_out = "not-32-hex-chars";
		std::vector<std::uint8_t> encoded;
		std::string error;
		check(!enroll_account(client, key, "code", 3600, 1000, encoded, error) && encoded.empty(),
			"an unexpected account id format issues no ticket rather than guessing");
	}
	{
		FakeMasterClient client;
		std::vector<std::uint8_t> encoded;
		std::string error;
		check(!enroll_account(client, key, "", 3600, 1000, encoded, error),
			"an empty exchange code is rejected before any network call");
		check(!enroll_account(client, key, std::string(300, 'a'), 3600, 1000, encoded, error),
			"an implausibly long exchange code is rejected before any network call");
		check(!enroll_account(client, key, "code", 0, 1000, encoded, error),
			"a zero TTL is rejected");
	}

	std::printf("%s\n", failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
	return failures == 0 ? 0 : 1;
}
