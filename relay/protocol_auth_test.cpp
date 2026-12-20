// Tests that per-account ticket authentication (relay/ticket.h) can be
// enabled in Processor without changing behavior for the default,
// unauthenticated constructor used by protocol_test.cpp and production code
// that has not opted in.
#include "protocol.h"
#include <cstdio>
#include <vector>

namespace {
using namespace voice_relay;
namespace p = voice_relay::protocol;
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

Frame make_auth_ticket_frame(const secure::Key& key, std::uint64_t expiry, std::uint8_t account_offset = 1) {
	Ticket ticket;
	ticket.account_id = test_account(account_offset);
	ticket.expires_at_unix = expiry;
	std::vector<std::uint8_t> encoded;
	std::string error;
	issue_ticket(key, ticket, encoded, error);
	return Frame{p::auth_ticket, std::move(encoded)};
}

bool reply_is(const p::Outcome& outcome, ClientId recipient, std::uint8_t command, p::Status status) {
	return outcome.status == status && outcome.deliveries.size() == 1 &&
		outcome.deliveries[0].recipient == recipient && outcome.deliveries[0].frame.type == p::reply &&
		outcome.deliveries[0].frame.payload == std::vector<std::uint8_t>{command, static_cast<std::uint8_t>(status)};
}
}

int main() {
	const secure::Key key = test_key();
	const secure::Key wrong_key = test_key(1);
	const ClientId client = 42;

	// Default constructor: unchanged behavior, auth_ticket is simply unknown.
	p::Processor unauthenticated;
	check(reply_is(unauthenticated.process(client, Frame{p::join, {'r', 'e', 'd'}}), client, p::join, p::Status::ok),
		"default Processor still allows join without any ticket");
	check(reply_is(unauthenticated.process(client, Frame{p::auth_ticket, {}}), client, p::auth_ticket,
		p::Status::unknown_command), "auth_ticket is an unrecognized command when auth is not enabled");

	// Opt-in constructor with a fixed clock: gates every other command.
	auto fixed_clock = []() -> std::uint64_t { return 1000; };
	p::Processor gated(key, fixed_clock);
	check(reply_is(gated.process(client, Frame{p::join, {'r', 'e', 'd'}}), client, p::join, p::Status::unauthenticated),
		"join is rejected before a valid ticket is presented");
	check(reply_is(gated.process(client, Frame{p::audio, {1}}), client, p::audio, p::Status::unauthenticated),
		"audio is rejected before a valid ticket is presented");
	check(reply_is(gated.process(client, Frame{p::heartbeat, {}}), client, p::heartbeat, p::Status::unauthenticated),
		"heartbeat is rejected before account authentication");
	check(reply_is(gated.process(client, Frame{p::presence_query, std::vector<std::uint8_t>(Ticket::account_id_size)}),
		client, p::presence_query, p::Status::unauthenticated),
		"presence lookup is rejected before account authentication");

	Frame expired = make_auth_ticket_frame(key, 999);
	check(reply_is(gated.process(client, expired), client, p::auth_ticket, p::Status::invalid_payload),
		"an already-expired ticket is rejected");
	check(reply_is(gated.process(client, Frame{p::join, {'r', 'e', 'd'}}), client, p::join, p::Status::unauthenticated),
		"a rejected ticket does not authenticate the client");

	Frame wrongSigner = make_auth_ticket_frame(wrong_key, 2000);
	check(reply_is(gated.process(client, wrongSigner), client, p::auth_ticket, p::Status::invalid_payload),
		"a ticket signed with the wrong key is rejected");

	Frame valid = make_auth_ticket_frame(key, 2000);
	check(reply_is(gated.process(client, valid), client, p::auth_ticket, p::Status::ok),
		"a valid, unexpired ticket is accepted");
	check(reply_is(gated.process(client, Frame{p::heartbeat, {}}), client, p::heartbeat, p::Status::ok) &&
		reply_is(gated.process(client, Frame{p::heartbeat, {1}}), client, p::heartbeat, p::Status::invalid_payload),
		"authenticated heartbeats require an empty payload");
	check(reply_is(gated.process(client, Frame{p::join, {'r', 'e', 'd'}}), client, p::join, p::Status::ok),
		"join succeeds once authenticated");
	Frame presenceRequest{p::presence_query, {}};
	for (const auto& account : {test_account(1), test_account(2), test_account(3)})
		presenceRequest.payload.insert(presenceRequest.payload.end(), account.begin(), account.end());
	Frame audioFrame{p::audio, {1}};
	gated.process(99, valid);
	gated.process(99, Frame{p::join, {'r', 'e', 'd'}});
	auto delivered = gated.process(client, audioFrame);
	check(delivered.status == p::Status::ok && delivered.deliveries.size() == 1 &&
		delivered.deliveries[0].recipient == 99, "authenticated client can route audio normally");
	gated.process(100, make_auth_ticket_frame(key, 2000, 2));
	auto presence = gated.process(client, presenceRequest);
	const std::vector<std::uint8_t> expectedPresence = [] {
		std::vector<std::uint8_t> bytes;
		for (const auto& account : {test_account(1), test_account(2)})
			bytes.insert(bytes.end(), account.begin(), account.end());
		return bytes;
	}();
	check(presence.status == p::Status::ok && presence.deliveries.size() == 1 &&
		presence.deliveries[0].recipient == client && presence.deliveries[0].frame.type == p::presence_result &&
		presence.deliveries[0].frame.payload == expectedPresence,
		"presence query returns only authenticated accounts from the requested IDs");
	check(reply_is(gated.process(client, Frame{p::presence_query, {1}}), client, p::presence_query,
		p::Status::invalid_payload) &&
		reply_is(gated.process(client, Frame{p::presence_query, std::vector<std::uint8_t>(
			(p::max_presence_accounts + 1) * Ticket::account_id_size)}), client, p::presence_query,
			p::Status::invalid_payload), "presence queries reject malformed or oversized account lists");
	check(reply_is(unauthenticated.process(client, presenceRequest), client, p::presence_query,
		p::Status::unknown_command), "presence lookup is unavailable on legacy relays without account authentication");

	auto left = gated.process(client, Frame{p::leave, {}});
	check(left.status == p::Status::ok && gated.account_id(client) &&
		*gated.account_id(client) == test_account(1), "leaving a room retains the authenticated account");
	check(reply_is(gated.process(client, audioFrame), client, p::audio, p::Status::not_joined),
		"an authenticated player outside a match cannot send audio");
	check(gated.process(99, audioFrame).deliveries.empty(),
		"an authenticated player outside a match does not receive room audio");
	check(reply_is(gated.process(client, Frame{p::join, {'b', 'l', 'u', 'e'}}), client, p::join, p::Status::ok),
		"an authenticated player can join a new room without another ticket");

	gated.disconnect(100);
	const auto disconnectedAccount = test_account(2);
	auto offlinePresence = gated.process(client, Frame{p::presence_query,
		std::vector<std::uint8_t>(disconnectedAccount.begin(), disconnectedAccount.end())});
	check(offlinePresence.status == p::Status::ok && offlinePresence.deliveries.size() == 1 &&
		offlinePresence.deliveries[0].frame.type == p::presence_result && offlinePresence.deliveries[0].frame.payload.empty(),
		"disconnected accounts are omitted from later presence results");
	auto disconnected = gated.disconnect(client);
	check(disconnected.status == p::Status::ok, "disconnect succeeds for an authenticated client");
	check(reply_is(gated.process(client, Frame{p::join, {'r', 'e', 'd'}}), client, p::join, p::Status::unauthenticated),
		"disconnect clears authentication; the same client id must re-authenticate");
	check(gated.account_id(99) && *gated.account_id(99) == test_account(1),
		"disconnecting one session does not log out another session for the same account");
	gated.process(99, Frame{p::leave, {}});
	gated.disconnect(99);
	check(gated.account_id(99) == nullptr, "disconnect outside a room clears authentication");

	BanList bans{test_account(1)};
	p::Processor moderated(key, fixed_clock, bans);
	check(reply_is(moderated.process(client, valid), client, p::auth_ticket, p::Status::unauthenticated),
		"a valid ticket for a banned account is rejected");
	check(reply_is(moderated.process(client, Frame{p::join, {'r'}}), client, p::join, p::Status::unauthenticated),
		"a banned account cannot join");
	Frame allowed = make_auth_ticket_frame(key, 2000, 2);
	check(reply_is(moderated.process(99, allowed), 99, p::auth_ticket, p::Status::ok),
		"another account can authenticate");
	check(moderated.account_id(99) && *moderated.account_id(99) == test_account(2),
		"the verified account ID is exposed for logging");
	check(moderated.account_id(client) == nullptr, "the rejected account is not authenticated");

	return failures ? 1 : 0;
}
