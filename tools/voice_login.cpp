// Standalone CLI helper that gets a player enrolled for automatic voice
// relay auth without ever touching the running game process.
//
// UT4's own in-game login screen talks to UT4MasterServer directly with
// grant_type=password (see UT4MasterServer's SessionController -- this is
// documented as "the way UT's login screen works when you start the game
// without launcher"). This tool performs that exact same public handshake
// once, from outside the game, then uses two separate one-time exchange codes.
// UT4MasterServer permits only one active exchange code per account/client, so
// the enrollment code must be redeemed before the game code is created:
//
//   1. password login -> access_token            (never stored)
//   2. access_token -> exchange_code #1 (enroll)  -> POST to ticket_service
//      -> signed relay ticket -> relay/ticket_store.h (DPAPI, this user only)
//   3. after enrollment, access_token -> exchange_code #2 (game), printed so
//      the launcher script can pass it to UnrealTournament.exe as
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
#include <windows.h>
#include <winhttp.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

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

bool read_console_line(bool echo, std::wstring& value, std::string& error) {
	HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
	DWORD original_mode = 0;
	if (input == INVALID_HANDLE_VALUE || !GetConsoleMode(input, &original_mode)) {
		error = "account setup requires a Windows console";
		return false;
	}
	DWORD input_mode = original_mode | ENABLE_LINE_INPUT | ENABLE_PROCESSED_INPUT;
	if (echo) input_mode |= ENABLE_ECHO_INPUT;
	else input_mode &= ~ENABLE_ECHO_INPUT;
	if (!SetConsoleMode(input, input_mode)) {
		error = "could not configure secure console input";
		return false;
	}

	std::vector<wchar_t> buffer(4096);
	auto wipe_buffer = [&]() {
		if (!echo) SecureZeroMemory(buffer.data(), buffer.size() * sizeof(wchar_t));
	};
	DWORD characters_read = 0;
	BOOL read_ok = ReadConsoleW(input, buffer.data(), static_cast<DWORD>(buffer.size() - 1),
		&characters_read, nullptr);
	DWORD read_error = read_ok ? ERROR_SUCCESS : GetLastError();
	SetConsoleMode(input, original_mode);
	if (!echo) {
		DWORD written = 0;
		WriteConsoleW(GetStdHandle(STD_OUTPUT_HANDLE), L"\r\n", 2, &written, nullptr);
	}
	if (!read_ok) {
		wipe_buffer();
		error = "could not read Unicode console input: " + std::to_string(read_error);
		return false;
	}
	bool complete_line = characters_read > 0 &&
		(buffer[characters_read - 1] == L'\n' || buffer[characters_read - 1] == L'\r');
	if (!complete_line && characters_read == buffer.size() - 1) {
		wipe_buffer();
		error = "account input is too long";
		return false;
	}
	while (characters_read > 0 &&
		(buffer[characters_read - 1] == L'\n' || buffer[characters_read - 1] == L'\r')) {
		--characters_read;
	}
	value.assign(buffer.data(), characters_read);
	wipe_buffer();
	return true;
}

bool utf8_from_wide(const std::wstring& text, std::string& utf8, std::string& error) {
	if (text.empty()) {
		utf8.clear();
		return true;
	}
	int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
		static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
	if (length <= 0) {
		error = "account input contains invalid Unicode";
		return false;
	}
	utf8.resize(static_cast<size_t>(length));
	if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
		utf8.data(), length, nullptr, nullptr) != length) {
		error = "could not convert account input to UTF-8";
		utf8.clear();
		return false;
	}
	return true;
}

void wipe(std::wstring& text) {
	if (!text.empty()) SecureZeroMemory(text.data(), text.size() * sizeof(wchar_t));
	text.clear();
}

void wipe(std::string& text) {
	if (!text.empty()) SecureZeroMemory(text.data(), text.size());
	text.clear();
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

// Keeps the console open with a visible message until the user presses a
// key, so the GUI installer's CREATE_NEW_CONSOLE window doesn't vanish the
// instant this process exits -- without this, any error printed just above
// would never be readable.
void pause_before_exit() {
	std::printf("\nPress Enter to close this window...");
	std::fflush(stdout);
	HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
	DWORD mode = 0;
	if (input != INVALID_HANDLE_VALUE && GetConsoleMode(input, &mode)) {
		wchar_t discard[256]{};
		DWORD read = 0;
		ReadConsoleW(input, discard, ARRAYSIZE(discard) - 1, &read, nullptr);
	}
}

int run() {
	std::string ticket_host_utf8 = env_or("VIVOX_TICKET_HOST", kDefaultTicketHost);
	std::wstring ticket_host = widen(ticket_host_utf8);
	unsigned short ticket_port = env_port_or("VIVOX_TICKET_PORT", 443);
	std::wstring master_host = widen(env_or("VIVOX_MASTER_HOST", "master-ut4.timiimit.com"));
	std::string basic_auth = env_or("VIVOX_CLIENT_BASIC_AUTH",
		"Basic MzRhMDJjZjhmNDQxNGUyOWIxNTkyMTg3NmRhMzZmOWE6ZGFhZmJjY2M3Mzc3NDUwMzlkZmZlNTNkOTRmYzc2Y2Y=");

	std::printf("UT4 account login (used once to set up automatic voice chat auth)\n");
	constexpr int max_login_attempts = 3;
	std::string access_token, error;
	bool authenticated = false;
	for (int attempt = 1; attempt <= max_login_attempts; ++attempt) {
		std::printf("Username: ");
		std::fflush(stdout);
		std::wstring username_wide;
		std::wstring password_wide;
		std::string username;
		std::string password;
		error.clear();
		if (!read_console_line(true, username_wide, error) || !utf8_from_wide(username_wide, username, error)) {
			std::fprintf(stderr, "voice_login: could not read username: %s\n", error.c_str());
			return 1;
		}
		std::printf("Password: ");
		std::fflush(stdout);
		if (!read_console_line(false, password_wide, error) || !utf8_from_wide(password_wide, password, error)) {
			wipe(password_wide);
			wipe(password);
			std::fprintf(stderr, "voice_login: could not read password: %s\n", error.c_str());
			return 1;
		}
		wipe(password_wide);

		authenticated = password_login(master_host, basic_auth, username, password, access_token, error);
		wipe(password);
		if (authenticated) break;
		wipe(access_token);
		// The master server's OAuth token endpoint rejects bad credentials with
		// any 4xx status (commonly 400 invalid_grant, sometimes 401) -- not
		// just 401. Only retry on those; a 5xx or transport-level failure
		// (network down, DNS failure, etc.) won't be fixed by trying again
		// with a different password, so fail immediately in that case.
		if (error.rfind("server returned HTTP 4", 0) != 0) {
			std::fprintf(stderr, "voice_login: login failed: %s\n", error.c_str());
			return 1;
		}
		int remaining = max_login_attempts - attempt;
		if (remaining > 0) {
			std::fprintf(stderr, "Login rejected. Check the username and password. %d attempt%s remaining.\n\n",
				remaining, remaining == 1 ? "" : "s");
		}
	}
	if (!authenticated) {
		std::fprintf(stderr, "voice_login: login failed after %d attempts: %s\n", max_login_attempts, error.c_str());
		return 1;
	}

	std::string enroll_code;
	if (!mint_exchange_code(master_host, access_token, enroll_code, error)) {
		wipe(access_token);
		std::fprintf(stderr, "voice_login: could not obtain the enrollment exchange code: %s\n", error.c_str());
		return 1;
	}

	std::vector<std::uint8_t> ticket_bytes;
	voice_relay::secure::Key relay_key{};
	if (!enroll_ticket(ticket_host, ticket_port, enroll_code, ticket_bytes, relay_key, error)) {
		wipe(access_token);
		SecureZeroMemory(relay_key.data(), relay_key.size());
		std::fprintf(stderr, "voice_login: ticket enrollment failed: %s\n", error.c_str());
		return 1;
	}

	std::string game_code;
	if (!mint_exchange_code(master_host, access_token, game_code, error)) {
		wipe(access_token);
		SecureZeroMemory(relay_key.data(), relay_key.size());
		std::fprintf(stderr, "voice_login: could not obtain the game exchange code: %s\n", error.c_str());
		return 1;
	}
	wipe(access_token);
	const std::string key_path = voice_relay::secure::enrolled_key_path();
	std::vector<std::uint8_t> relay_key_bytes(relay_key.begin(), relay_key.end());
	bool key_saved = !key_path.empty() && voice_relay::TicketStore::save(relay_key_bytes, error, key_path);
	SecureZeroMemory(relay_key.data(), relay_key.size());
	SecureZeroMemory(relay_key_bytes.data(), relay_key_bytes.size());
	if (!key_saved) {
		std::fprintf(stderr, "voice_login: could not save automatic relay credentials: %s\n", error.c_str());
		return 1;
	}
	if (!voice_relay::TicketStore::save(ticket_bytes, error)) {
		std::fprintf(stderr, "voice_login: could not save ticket: %s\n", error.c_str());
		return 1;
	}

	std::vector<std::uint8_t> verified_key;
	std::vector<std::uint8_t> verified_ticket;
	bool verified = voice_relay::TicketStore::load(verified_key, error, key_path) &&
		verified_key.size() == voice_relay::secure::Key{}.size() &&
		voice_relay::TicketStore::load(verified_ticket, error) &&
		verified_ticket.size() == voice_relay::Ticket::encoded_size;
	if (!verified_key.empty()) SecureZeroMemory(verified_key.data(), verified_key.size());
	if (!verified_ticket.empty()) SecureZeroMemory(verified_ticket.data(), verified_ticket.size());
	if (!verified) {
		if (error.empty()) error = "cached credentials have unexpected sizes";
		std::fprintf(stderr, "voice_login: saved credentials could not be verified: %s\n", error.c_str());
		return 1;
	}

	// The launcher script captures this single line to pass the game its own,
	// still-unused, one-time exchange code (see client launcher integration).
	std::printf("VOICE_LOGIN_OK\n");
	std::printf("GAME_EXCHANGE_CODE=%s\n", game_code.c_str());
	return 0;
}

} // namespace

int main() {
	int exit_code = run();
	pause_before_exit();
	return exit_code;
}
