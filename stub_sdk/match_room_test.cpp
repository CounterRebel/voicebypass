#include "match_room.h"
#include "../relay/protocol.h"
#include <cstdio>

int main() {
	stub_sdk::MatchRoomTracker first, second;
	int failures = 0;
	auto check = [&](bool ok, const char* text) {
		std::printf("%s: %s\n", ok ? "PASS" : "FAIL", text);
		if (!ok) ++failures;
	};
	first.on_load_map("LogLoad: LoadMap: 64.42.181.188:8010//Game/Maps/DM-Underland?Team=1?RankCheck=10");
	second.on_load_map("LogLoad: LoadMap: 64.42.181.188:8010//Game/Maps/DM-Underland?Team=0?RankCheck=14");
	check(!first.room().empty() && first.room() == second.room(), "players in same match share room regardless of team and rank");
	const std::string room = first.room();
	first.on_load_map("LogLoad: LoadMap: /Game/Maps/DM-Underland");
	check(first.room() == room, "map-only duplicate preserves room");
	second.on_load_map("LogLoad: LoadMap: 64.42.181.188:8000//Game/Maps/DM-Underland?Team=0");
	check(!second.room().empty() && second.room() != room, "different server port means different room");
	voice_relay::protocol::Processor relay;
	auto join = [&](voice_relay::ClientId id, const std::string& channel) {
		voice_relay::Frame frame{voice_relay::protocol::join, {channel.begin(), channel.end()}};
		return relay.process(id, frame).status == voice_relay::protocol::Status::ok;
	};
	const bool joined = join(1, room) && join(2, room) && join(3, second.room());
	voice_relay::Frame yellow{voice_relay::protocol::audio, {'V', 'B', 'V', '1', 0, 1, 0, 0, 42}};
	const auto result = relay.process(1, yellow);
	check(joined && result.status == voice_relay::protocol::Status::ok && result.deliveries.size() == 1 &&
		result.deliveries[0].recipient == 2, "FFA voice reaches same-match player but not different match");
	first.on_load_map("LogLoad: LoadMap: /Game/Maps/UT-Entry?closed");
	check(first.room().empty(), "return to menu clears room");
	first.on_load_map("LogLoad: LoadMap: bad:0//Game/Maps/DM-Underland");
	check(first.room().empty(), "invalid endpoint never creates a room");
	first.on_load_map("LogLoad: LoadMap: 64.42.181.188:8010//Game/Maps/DM-Underland");
	first.on_load_map("LogLoad: LoadMap: /Game/Maps/CTF-Face");
	check(first.room().empty(), "unidentified new map does not reuse stale room");
	return failures ? 1 : 0;
}
