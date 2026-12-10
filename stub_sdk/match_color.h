#pragma once
#include <string>
#include <string_view>
#include <utility>

namespace stub_sdk {

enum class MatchColor { unchanged, unknown, yellow, red, blue };

class MatchColorTracker {
public:
	MatchColor on_load_map(std::string_view line) {
		const auto mapStart = line.find("/Game/");
		std::string map;
		if (mapStart != std::string_view::npos) {
			const auto mapEnd = line.find_first_of("?\r\n ", mapStart);
			map = std::string(line.substr(mapStart, mapEnd - mapStart));
		}

		const auto game = line.find("?game=");
		const auto team = line.find("?Team=");
		if (game == std::string_view::npos && team == std::string_view::npos &&
			!map.empty() && map == last_map_) {
			return MatchColor::unchanged;
		}
		last_map_ = std::move(map);

		if (game != std::string_view::npos) {
			const auto start = game + 6;
			const auto end = line.find_first_of("?\r\n ", start);
			const auto mode = line.substr(start, end - start);
			if (mode == "/Script/UnrealTournament.UTDMGameMode") return MatchColor::yellow;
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

private:
	std::string last_map_;
};

} // namespace stub_sdk
