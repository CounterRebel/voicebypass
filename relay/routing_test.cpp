// Deterministic tests for the isolated relay routing state; no sockets are used.
#include "routing.h"
#include <cstdio>
#include <string>
#include <vector>

namespace {
int failures = 0;

void check(bool condition, const char* description) {
	std::printf("%s: %s\n", condition ? "PASS" : "FAIL", description);
	if (!condition) ++failures;
}
}

int main() {
	using voice_relay::Result;
	using voice_relay::Routing;
	Routing routing;
	check(routing.join(0, "red") == Result::invalid_client, "reject zero client ID");
	check(routing.join(1, "") == Result::invalid_channel, "reject empty channel");
	check(routing.join(1, "bad channel") == Result::invalid_channel, "reject invalid channel character");
	check(routing.join(1, std::string("a\0b", 3)) == Result::invalid_channel, "reject embedded NUL");
	check(routing.join(1, std::string(Routing::max_channel_length + 1, 'a')) == Result::invalid_channel,
		"reject oversized channel");
	check(routing.join(1, std::string(Routing::max_channel_length, 'a')) == Result::ok,
		"accept maximum channel length");
	check(routing.join(1, "red") == Result::ok && routing.join(2, "red") == Result::ok &&
		routing.join(3, "blue") == Result::ok && routing.join(4, "red") == Result::ok,
		"join clients in separate channels");
	auto result = routing.route(1, 1200);
	check(result.result == Result::ok && result.recipients == std::vector<voice_relay::ClientId>{2, 4},
		"route to matching members only, excluding sender");
	result = routing.route(3, 1);
	check(result.result == Result::ok && result.recipients.empty(), "single member has no recipients");
	check(routing.join(5, "Red") == Result::ok && routing.route(5, 1).recipients.empty() &&
		routing.route(1, 1).recipients == std::vector<voice_relay::ClientId>{2, 4},
		"channel matching is case sensitive");
	check(routing.route(0, 1).result == Result::invalid_client &&
		routing.route(99, 1).result == Result::not_joined, "reject unknown senders");
	const auto empty = routing.route(1, 0);
	const auto oversized = routing.route(1, Routing::max_payload_length + 1);
	check(empty.result == Result::invalid_payload && empty.recipients.empty() &&
		oversized.result == Result::invalid_payload && oversized.recipients.empty(),
		"reject payload lengths outside bounds without recipients");
	check(routing.join(2, "bad channel") == Result::invalid_channel &&
		routing.route(2, 1).recipients == std::vector<voice_relay::ClientId>{1, 4},
		"invalid join preserves existing membership");
	check(routing.join(2, "blue") == Result::ok &&
		routing.route(2, 1).recipients == std::vector<voice_relay::ClientId>{3} &&
		routing.route(1, 1).recipients == std::vector<voice_relay::ClientId>{4},
		"channel change moves membership without duplication");
	check(routing.leave(0) == Result::invalid_client && routing.leave(2) == Result::ok &&
		routing.leave(2) == Result::not_joined && routing.route(2, 1).result == Result::not_joined &&
		routing.route(3, 1).recipients.empty(), "leave removes membership");

	Routing full;
	bool all_joined = true;
	for (voice_relay::ClientId id = 1; id <= Routing::max_clients; ++id)
		all_joined = all_joined && full.join(id, "room") == Result::ok;
	check(all_joined && full.route(1, 1).recipients.size() == Routing::max_clients - 1,
		"accept exactly the client capacity");
	check(full.join(Routing::max_clients + 1, "room") == Result::capacity_reached &&
		full.join(1, "other") == Result::ok && full.route(1, 1).recipients.empty(),
		"capacity blocks new clients but permits existing clients to move");
	check(full.leave(2) == Result::ok && full.join(Routing::max_clients + 1, "room") == Result::ok &&
		full.route(Routing::max_clients + 1, 1).recipients.size() == Routing::max_clients - 2,
		"leaving frees capacity");
	return failures ? 1 : 0;
}
