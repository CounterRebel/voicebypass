// Standalone CLI helper that gets a player enrolled for automatic voice
// relay auth without ever touching the running game process.
//
// UT4's own in-game login screen talks to UT4MasterServer directly with
// grant_type=password (see UT4MasterServer's SessionController -- this is
// documented as "the way UT's login screen works when you start the game
// without launcher"). This tool performs that exact same public handshake
// once, from outside the game, then mints TWO separate one-time exchange
// codes from the resulting session (exchange codes are single-use, so the
// same one cannot both enroll a ticket AND be handed to the game):
//
//   1. password login -> access_token            (never stored)
//   2. access_token -> exchange_code #1 (enroll)  -> POST to ticket_service
//      -> signed relay ticket -> relay/ticket_store.h (DPAPI, this user only)
//   3. access_token -> exchange_code #2 (game)    -> printed so the launcher
//      script can pass it to UnrealTournament.exe as
//      -AUTH_LOGIN=unused -AUTH_PASSWORD=<code> -AUTH_TYPE=exchangecode
//
// The password itself is only ever held in memory and is never written to
// disk or logged. Run this once per login; after that the cached ticket in
// ticket_store lets the voice client auto-connect without asking again
// until the ticket expires.
//
// Build (same pattern as the rest of relay/ and ticket_service/, no CMake
// project yet):
//
//   cl /nologo /EHsc /std:c++17 voice_login.cpp ws2_32.lib winhttp.lib crypt32.lib /Fe:voice_login.exe
//
// Run with:
//   voice_login.exe
//
// VIVOX_TICKET_HOST defaults to this deployment's ticket_service (see
// kDefaultTicketHost below). Set the VIVOX_TICKET_HOST/VIVOX_TICKET_PORT
// environment variables only to override it (e.g. for a second server).
//
// winsock2.h must come before anything that pulls in windows.h (winhttp
// headers), same reason as ticket_service/main.cpp.
#include <winsock2.h>
#include <ws2tcpip.h>
#include "../ticket_service/text_util.h"
#include "../ticket_service/winhttp_request.h"
#include "../relay/ticket_store.h"
#include "../relay/ticket.h"
#include <conio.h>
#include <windows.h>
#include <winhttp.h>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {

// This project's own deployed ticket_service (Contabo VPS running
// ticket_service.exe behind Caddy's automatic HTTPS, using the free sslip.io
// wildcard-DNS service so a real certificate can be issued without owning a
// domain). Update this and rebuild if the ticket service ever moves to a
// different VPS/IP, same as RELAY_HOST in src\client_installer.cpp.
constexpr const char* kDefaultTicketHost = "45-66-136-15.sslip.io";

std::wstring widen(const std::string& text) { return ticket_service::widen_utf8(text); }

std::string env_or(const char* name, const std::string& fallback) {
	char value[1024]{};
	DWORD length = GetEnvironmentVariableA(name, value, static_cast<DWORD>(sizeof(value)));
	if (length == 0 || length >= sizeof(value)) return fallback;
	return std::string(value, length);
}

unsigned short env_port_or(const char* name, unsigned short fallback) {
	std::string text = env_or(name, std::string());
	if (text.empty()) return fallback;
	char* end = nullptr;
	unsigned long value = std::strtoul(text.c_str(), &end, 10);
	if (end == text.c_str() || *end != '\0' || value == 0 || value > 65535) return fallback;
	return static_cast<unsigned short>(value);
}

// Reads a line from the console without echoing it, so the password never
// appears on screen or in any terminal scrollback/log capture.
std::string read_password() {
	std::string password;
	for (;;) {
		int ch = _getch();
		if (ch == '\r' || ch == '\n') break;
		if (ch == '\b' || ch == 127) { // backspace
			if (!password.empty()) password.pop_back();
			continue;
		}
		if (ch == 3) { // Ctrl+C
			std::exit(130);
		}
		password.push_back(static_cast<char>(ch));
	}
	std::putchar('\n');
	return password;
}

bool password_login(const std::wstring& master_host, const std::string& basic_auth, const std::string& username,
	const std::string& password, std::string& access_token, std::string& error) {
	std::string body = "grant_type=password&username=" + ticket_service::url_encode(username) +
		"&password=" + ticket_service::url_encode(password);
	std::string response;
	if (!ticket_service::https_post(master_host, INTERNET_DEFAULT_HTTPS_PORT, L"/account/api/oauth/token",
			"Authorization: " + basic_auth + "\r\n", "application/x-www-form-urlencoded", body, response, error))
		return false;
	if (!ticket_service::json_string_field(response, "access_token", access_token)) {
		error = "master server login response had no access_token";
		return false;
	}
	return true;
}

bool mint_exchange_code(const std::wstring& master_host, const std::string& access_token, std::string& code,
	std::string& error) {
	std::string response;
	if (!ticket_service::https_get(master_host, INTERNET_DEFAULT_HTTPS_PORT, L"/account/api/oauth/exchange",
			"Authorization: Bearer " + access_token + "\r\n", response, error))
		return false;
	if (!ticket_service::json_string_field(response, "code", code)) {
		error = "master server exchange response had no code";
		return false;
	}
	return true;
}

bool enroll_ticket(const std::wstring& ticket_host, unsigned short ticket_port, const std::string& exchange_code,
	std::vector<std::uint8_t>& ticket_bytes, voice_relay::secure::Key& relay_key, std::string& error) {
	std::string request_body = ticket_service::json_object_single_field("exchange_code", exchange_code);
	std::string response;
	if (!ticket_service::https_post(ticket_host, ticket_port, L"/enroll", std::string(), "application/json",
			request_body, response, error))
		return false;
	std::string ticket_hex;
	if (!ticket_service::json_string_field(response, "ticket", ticket_hex)) {
		error = "ticket_service response had no ticket";
		return false;
	}
	std::string key_hex;
	if (!ticket_service::json_string_field(response, "relay_key", key_hex) ||
		!voice_relay::secure::parse_key(key_hex, relay_key, error)) {
		error = "ticket_service did not provide a valid automatic relay key; update the VPS service";
		return false;
	}
	if (ticket_hex.size() != voice_relay::Ticket::encoded_size * 2) {
		error = "ticket_service returned a malformed ticket";
		return false;
	}
	ticket_bytes.resize(ticket_hex.size() / 2);
	if (!ticket_service::hex_decode(ticket_hex, ticket_bytes.data(), ticket_bytes.size())) {
		error = "ticket_service returned a malformed ticket";
		return false;
	}
	return true;
}

} // namespace

int main() {
	std::string ticket_host_utf8 = env_or("VIVOX_TICKET_HOST", kDefaultTicketHost);
	std::wstring ticket_host = widen(ticket_host_utf8);
	unsigned short ticket_port = env_port_or("VIVOX_TICKET_PORT", 443);
	std::wstring master_host = widen(env_or("VIVOX_MASTER_HOST", "master-ut4.timiimit.com"));
	std::string basic_auth = env_or("VIVOX_CLIENT_BASIC_AUTH",
		"Basic MzRhMDJjZjhmNDQxNGUyOWIxNTkyMTg3NmRhMzZmOWE6ZGFhZmJjY2M3Mzc3NDUwMzlkZmZlNTNkOTRmYzc2Y2Y=");

	std::printf("UT4 account login (used once to set up automatic voice chat auth)\n");
	std::printf("Username: ");
	std::string username;
	std::getline(std::cin, username);
	std::printf("Password: ");
	std::string password = read_password();

	std::string access_token, error;
	bool ok = password_login(master_host, basic_auth, username, password, access_token, error);
	// Wipe the password from memory as soon as we're done with it.
	std::fill(password.begin(), password.end(), '\0');
	password.clear();
	if (!ok) {
		std::fprintf(stderr, "voice_login: login failed: %s\n", error.c_str());
		return 1;
	}

	std::string enroll_code, game_code;
	if (!mint_exchange_code(master_host, access_token, enroll_code, error) ||
		!mint_exchange_code(master_host, access_token, game_code, error)) {
		std::fprintf(stderr, "voice_login: could not obtain an exchange code: %s\n", error.c_str());
		return 1;
	}
	access_token.clear();

	std::vector<std::uint8_t> ticket_bytes;
	voice_relay::secure::Key relay_key{};
	if (!enroll_ticket(ticket_host, ticket_port, enroll_code, ticket_bytes, relay_key, error)) {
		std::fprintf(stderr, "voice_login: ticket enrollment failed: %s\n", error.c_str());
		return 1;
	}
	const std::string key_path = voice_relay::secure::enrolled_key_path();
	if (key_path.empty() || !voice_relay::TicketStore::save(
		std::vector<std::uint8_t>(relay_key.begin(), relay_key.end()), error, key_path)) {
		std::fprintf(stderr, "voice_login: could not save automatic relay credentials: %s\n", error.c_str());
		return 1;
	}
	SecureZeroMemory(relay_key.data(), relay_key.size());
	if (!voice_relay::TicketStore::save(ticket_bytes, error)) {
		std::fprintf(stderr, "voice_login: could not save ticket: %s\n", error.c_str());
		return 1;
	}

	// The launcher script captures this single line to pass the game its own,
	// still-unused, one-time exchange code (see client launcher integration).
	std::printf("VOICE_LOGIN_OK\n");
	std::printf("GAME_EXCHANGE_CODE=%s\n", game_code.c_str());
	return 0;
}
