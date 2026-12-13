#pragma once

#include "ticket.h"
#include "..\ticket_service\text_util.h"
#include <array>
#include <fstream>
#include <set>
#include <string>

namespace voice_relay {

using AccountId = std::array<std::uint8_t, Ticket::account_id_size>;
using BanList = std::set<AccountId>;

inline bool load_ban_list(const std::string& path, BanList& bans, std::string& error) {
	std::ifstream input(path);
	if (!input.is_open()) {
		error = "cannot open ban list: " + path;
		return false;
	}
	BanList loaded;
	std::string line;
	std::size_t line_number = 0;
	while (std::getline(input, line)) {
		++line_number;
		if (!line.empty() && line.back() == '\r') line.pop_back();
		if (line.empty()) continue;
		AccountId account{};
		if (!ticket_service::hex_decode(line, account.data(), account.size())) {
			error = "invalid account ID in ban list at line " + std::to_string(line_number);
			return false;
		}
		loaded.insert(account);
	}
	if (input.bad()) {
		error = "failed reading ban list: " + path;
		return false;
	}
	bans = std::move(loaded);
	return true;
}

} // namespace voice_relay
