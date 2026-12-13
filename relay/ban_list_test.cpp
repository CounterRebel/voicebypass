#include "ban_list.h"
#include <cstdio>
#include <fstream>
#include <string>
#include <windows.h>

int main() {
	char directory[MAX_PATH]{};
	char path[MAX_PATH]{};
	if (!GetTempPathA(MAX_PATH, directory) || !GetTempFileNameA(directory, "vbn", 0, path)) return 1;
	int failures = 0;
	auto check = [&](bool ok, const char* message) {
		std::printf("%s: %s\n", ok ? "PASS" : "FAIL", message);
		if (!ok) ++failures;
	};
	auto write = [&](const char* text) {
		std::ofstream file(path, std::ios::binary | std::ios::trunc);
		file << text;
		return file.good();
	};
	voice_relay::BanList bans;
	std::string error;
	check(voice_relay::load_ban_list(path, bans, error) && bans.empty(), "empty list loads");
	check(write("00112233445566778899aabbccddeeff\r\n00112233445566778899AABBCCDDEEFF\n"), "write valid list");
	check(voice_relay::load_ban_list(path, bans, error) && bans.size() == 1, "valid IDs and case variants load once");
	check(write("00112233445566778899aabbccddeeff\ninvalid\n"), "write invalid list");
	check(!voice_relay::load_ban_list(path, bans, error) && error.find("line 2") != std::string::npos && bans.size() == 1,
		"invalid list fails without replacing existing bans");
	check(DeleteFileA(path) != FALSE, "remove temporary list");
	check(!voice_relay::load_ban_list(path, bans, error), "missing list fails closed");
	return failures ? 1 : 0;
}
