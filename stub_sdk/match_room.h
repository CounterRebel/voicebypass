#pragma once
#include <string>
#include <string_view>

namespace stub_sdk {

class MatchRoomTracker {
public:
	void on_load_map(std::string_view line) {
		constexpr std::string_view marker = "LogLoad: LoadMap: ";
		const auto begin = line.find(marker);
		if (begin == std::string_view::npos) return;
		const auto url = line.substr(begin + marker.size());
		const auto mapStart = url.find("/Game/");
		if (mapStart == std::string_view::npos) { room_.clear(); map_.clear(); return; }
		const auto mapEnd = url.find_first_of("?\r\n ", mapStart);
		const std::string map(url.substr(mapStart, mapEnd - mapStart));
		if (mapStart == 0) {
			if (map != map_ || url.find("?closed") != std::string_view::npos) room_.clear();
			map_ = map;
			return;
		}
		map_ = map;
		room_.clear();
		if (url[mapStart - 1] != '/') return;
		const auto endpoint = url.substr(0, mapStart - 1);
		const auto colon = endpoint.rfind(':');
		if (colon == std::string_view::npos || colon == 0 || colon + 1 == endpoint.size() || endpoint.size() > 30) return;
		unsigned int port = 0;
		for (std::size_t i = 0; i < endpoint.size(); ++i) {
			const char c = endpoint[i];
			if (i > colon) {
				if (c < '0' || c > '9') return;
				port = port * 10 + static_cast<unsigned int>(c - '0');
				if (port > 65535) return;
			} else if (i < colon && !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
				(c >= 'A' && c <= 'Z') || c == '.' || c == '-')) return;
		}
		if (port == 0) return;
		constexpr char hex[] = "0123456789abcdef";
		room_ = "M";
		for (char c : endpoint) {
			const unsigned char value = static_cast<unsigned char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
			room_.push_back(hex[value >> 4]);
			room_.push_back(hex[value & 15]);
		}
	}

	const std::string& room() const { return room_; }

private:
	std::string map_;
	std::string room_;
};

} // namespace stub_sdk
