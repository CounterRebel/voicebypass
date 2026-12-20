#include "match_color.h"
#include <cstdio>

int main() {
	using stub_sdk::MatchColor;
	stub_sdk::MatchColorTracker tracker;
	int failures = 0;
	auto check = [&](MatchColor actual, MatchColor expected, const char* label) {
		std::printf("%s: %s\n", actual == expected ? "PASS" : "FAIL", label);
		if (actual != expected) ++failures;
	};
	const std::string chunk = "AnnouncerStatus/A_Announcer_YouAreOnRedTeam\n"
		"LogLoad: LoadMap: host//Game/Maps/DM-Lea?Team=255\n"
		"AnnouncerStatus/A_Announcer_YouAreOnBlueTeam\n";
	std::size_t pos = 0;
	stub_sdk::MatchLogEvent event{};
	const bool ordered = stub_sdk::next_match_log_event(chunk, pos, event) &&
		event.kind == stub_sdk::MatchLogEventKind::announcer && event.line.find("RedTeam") != std::string_view::npos &&
		stub_sdk::next_match_log_event(chunk, pos, event) && event.kind == stub_sdk::MatchLogEventKind::load_map &&
		stub_sdk::next_match_log_event(chunk, pos, event) && event.kind == stub_sdk::MatchLogEventKind::announcer &&
		event.line.find("BlueTeam") != std::string_view::npos && !stub_sdk::next_match_log_event(chunk, pos, event);
	check(ordered ? MatchColor::blue : MatchColor::unknown, MatchColor::blue,
		"announcer and map events are consumed in chronological order");
	check(tracker.on_load_map("LogLoad: LoadMap: host//Game/Maps/DM-Lea?Team=0?game=/Script/UnrealTournament.UTTeamDMGameMode"),
		MatchColor::red, "team deathmatch on DM map uses team, not yellow");
	check(tracker.on_load_map("LogLoad: LoadMap: /Game/Maps/DM-Lea"),
		MatchColor::unchanged, "second load of same map preserves team");
	check(tracker.on_load_map("LogLoad: LoadMap: host//Game/Maps/DM-Lea?Team=255?game=/Script/UnrealTournament.UTTeamDMGameMode"),
		MatchColor::unknown, "unassigned team is unknown");
	check(tracker.on_load_map("LogLoad: LoadMap: host//Game/Maps/DM-Underland?Team=0?game=/Script/UnrealTournament.UTDMGameMode"),
		MatchColor::yellow, "explicit deathmatch is yellow despite Team=0");
	check(tracker.free_for_all() ? MatchColor::yellow : MatchColor::unknown,
		MatchColor::yellow, "explicit deathmatch enables free-for-all routing");
	check(stub_sdk::select_voice_color(tracker.free_for_all(), MatchColor::yellow, true,
		MatchColor::red, MatchColor::red), MatchColor::yellow,
		"deathmatch overrides authoritative red team and stale red log");
	check(stub_sdk::select_voice_color(tracker.free_for_all(), MatchColor::yellow, true,
		MatchColor::blue, MatchColor::unknown), MatchColor::yellow,
		"deathmatch overrides authoritative blue team");
	check(tracker.on_load_map("LogLoad: LoadMap: /Game/Maps/DM-Underland"),
		MatchColor::unchanged, "second load preserves free-for-all color");
	check(tracker.free_for_all() ? MatchColor::yellow : MatchColor::unknown,
		MatchColor::yellow, "second load preserves free-for-all mode");
	check(tracker.on_load_map("LogLoad: LoadMap: /Game/Maps/DM-Underland?Team=0"),
		MatchColor::yellow, "local deathmatch reload with team keeps free-for-all");
	check(tracker.on_load_map("LogLoad: LoadMap: /Game/Maps/DM-Lea"),
		MatchColor::unknown, "different DM map without game mode is not assumed free-for-all");
	check(tracker.free_for_all() ? MatchColor::yellow : MatchColor::unknown,
		MatchColor::unknown, "unknown new map clears free-for-all mode");
	check(tracker.on_load_map("LogLoad: LoadMap: host//Game/Maps/FR-Fort?Team=1?game=/Script/UnrealTournament.UTFlagRunGame"),
		MatchColor::blue, "flag run retains blue team");
	check(tracker.on_load_map("LogLoad: LoadMap: host//Game/Maps/CTF-Face?Team=0?game=/Script/UnrealTournament.UTCTFGameMode"),
		MatchColor::red, "capture the flag retains red team");
	check(tracker.on_load_map("LogLoad: LoadMap: host//Game/Maps/CTF-Face?Team=1?game=/Script/UnrealTournament.UTCTFGameMode"),
		MatchColor::blue, "capture the flag retains blue team");
	check(tracker.on_load_map("LogLoad: LoadMap: host//Game/Maps/DM-Lea?Team=10?game=/Script/UnrealTournament.UTTeamDMGameMode"),
		MatchColor::unknown, "team number must match exactly");
	check(stub_sdk::select_voice_color(tracker.free_for_all(), MatchColor::yellow, true,
		MatchColor::blue, MatchColor::red), MatchColor::blue,
		"team game uses fresh team rather than stale log");
	check(stub_sdk::select_voice_color(tracker.free_for_all(), MatchColor::yellow, true,
		MatchColor::unknown, MatchColor::red), MatchColor::unknown,
		"unknown fresh team fails closed");
	check(stub_sdk::select_voice_color(tracker.free_for_all(), MatchColor::yellow, false,
		MatchColor::blue, MatchColor::red), MatchColor::red,
		"stale team falls back to log");
	tracker.on_load_map("LogLoad: LoadMap: host//Game/Maps/DM-Lea?game=/Script/UnrealTournament.UTDMGameMode");
	check(tracker.on_load_map("LogLoad: LoadMap: host//Game/Maps/DM-Lea"),
		MatchColor::unknown, "network travel without game mode does not reuse deathmatch mode");
	tracker.on_load_map("LogLoad: LoadMap: host//Game/Maps/DM-Lea?game=/Script/UnrealTournament.UTDMGameMode");
	check(tracker.on_load_map("LogLoad: LoadMap: /Game/Maps/DM-Lea", true),
		MatchColor::unknown, "new room on same map does not reuse deathmatch mode");
	check(tracker.free_for_all() ? MatchColor::yellow : MatchColor::unknown,
		MatchColor::unknown, "new room clears free-for-all mode");
	return failures ? 1 : 0;
}
