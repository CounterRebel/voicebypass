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
	check(tracker.on_load_map("LogLoad: LoadMap: host//Game/Maps/DM-Lea?Team=0?game=/Script/UnrealTournament.UTTeamDMGameMode"),
		MatchColor::red, "team deathmatch on DM map uses team, not yellow");
	check(tracker.on_load_map("LogLoad: LoadMap: /Game/Maps/DM-Lea"),
		MatchColor::unchanged, "second load of same map preserves team");
	check(tracker.on_load_map("LogLoad: LoadMap: host//Game/Maps/DM-Lea?Team=255?game=/Script/UnrealTournament.UTTeamDMGameMode"),
		MatchColor::unknown, "unassigned team is unknown");
	check(tracker.on_load_map("LogLoad: LoadMap: host//Game/Maps/DM-Underland?Team=0?game=/Script/UnrealTournament.UTDMGameMode"),
		MatchColor::yellow, "explicit deathmatch is yellow despite Team=0");
	check(tracker.on_load_map("LogLoad: LoadMap: /Game/Maps/DM-Underland"),
		MatchColor::unchanged, "second load preserves free-for-all color");
	check(tracker.on_load_map("LogLoad: LoadMap: /Game/Maps/DM-Lea"),
		MatchColor::unknown, "different DM map without game mode is not assumed free-for-all");
	check(tracker.on_load_map("LogLoad: LoadMap: host//Game/Maps/FR-Fort?Team=1?game=/Script/UnrealTournament.UTFlagRunGame"),
		MatchColor::blue, "flag run retains blue team");
	check(tracker.on_load_map("LogLoad: LoadMap: host//Game/Maps/CTF-Face?Team=0?game=/Script/UnrealTournament.UTCTFGameMode"),
		MatchColor::red, "capture the flag retains red team");
	check(tracker.on_load_map("LogLoad: LoadMap: host//Game/Maps/CTF-Face?Team=1?game=/Script/UnrealTournament.UTCTFGameMode"),
		MatchColor::blue, "capture the flag retains blue team");
	check(tracker.on_load_map("LogLoad: LoadMap: host//Game/Maps/DM-Lea?Team=10?game=/Script/UnrealTournament.UTTeamDMGameMode"),
		MatchColor::unknown, "team number must match exactly");
	return failures ? 1 : 0;
}
