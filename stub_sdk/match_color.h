#pragma once
#include <string>
#include <string_view>
#include <utility>

namespace stub_sdk {

enum class MatchColor { unchanged, unknown, yellow, red, blue };

enum class MatchLogEventKind { load_map, announcer };
struct MatchLogEvent {
	MatchLogEventKind kind;
	std::string_view line;
};

inline bool next_match_log_event(std::string_view chunk, std::size_t& pos, MatchLogEvent& event) {
	const auto map = chunk.find("LogLoad: LoadMap:", pos);
	const auto announcer = chunk.find("AnnouncerStatus/A_Announcer", pos);
	if (map == std::string_view::npos && announcer == std::string_view::npos) return false;
	const bool isMap = announcer == std::string_view::npos || (map != std::string_view::npos && map < announcer);
	const auto start = isMap ? map : announcer;
	const auto end = chunk.find_first_of("\r\n", start);
	const auto stop = end == std::string_view::npos ? chunk.size() : end;
	event = {isMap ? MatchLogEventKind::load_map : MatchLogEventKind::announcer, chunk.substr(start, stop - start)};
	pos = stop;
	return true;
}

template<typename T>
T select_voice_color(bool freeForAll, T yellow, bool liveTeamFresh, T liveTeam, T logColor) {
	if (freeForAll) return yellow;
	return liveTeamFresh ? liveTeam : logColor;
}

class MatchColorTracker {
public:
	MatchColor on_load_map(std::string_view line, bool newRoom = false) {
		const auto mapStart = line.find("/Game/");
		std::string map;
		if (mapStart != std::string_view::npos) {
			const auto mapEnd = line.find_first_of("?\r\n ", mapStart);
			map = std::string(line.substr(mapStart, mapEnd - mapStart));
		}

		const auto game = line.find("?game=");
		const auto team = line.find("?Team=");
		if (!newRoom && game == std::string_view::npos && !map.empty() && map == last_map_) {
			const auto marker = line.find("LogLoad: LoadMap: ");
			const bool localLoad = marker != std::string_view::npos &&
				mapStart == marker + std::string_view("LogLoad: LoadMap: ").size();
			if (localLoad && team == std::string_view::npos) return MatchColor::unchanged;
			if (localLoad && free_for_all_) return MatchColor::yellow;
		}
		last_map_ = std::move(map);
		free_for_all_ = false;

		if (game != std::string_view::npos) {
			const auto start = game + 6;
			const auto end = line.find_first_of("?\r\n ", start);
			const auto mode = line.substr(start, end - start);
			free_for_all_ = mode == "/Script/UnrealTournament.UTDMGameMode";
			if (free_for_all_) return MatchColor::yellow;
		}
		if (team != std::string_view::npos) {
			const auto start = team + 6;
			const auto end = line.find_first_of("?\r\n ", start);
			const auto value = line.substr(start, end - start);
			if (value == "0") return MatchColor::red;
			if (value == "1") return MatchColor::blue;
		}
		return MatchColor::unknown;
	}

	bool free_for_all() const { return free_for_all_; }

private:
	std::string last_map_;
	bool free_for_all_ = false;
};

} // namespace stub_sdk
