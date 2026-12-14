// Build: cl /nologo /EHsc /std:c++17 tools\voice_login_test.cpp /Fe:build\voice_login_test.exe
// All HTTP calls are mocked; DPAPI files use an isolated temporary directory.
#include <winsock2.h>
#include <ws2tcpip.h>
#include "../ticket_service/winhttp_request.h"
#include <cstdio>
#include <vector>

namespace ticket_service {
bool test_https_get(const std::wstring&, INTERNET_PORT, const std::wstring&,
	const std::string&, std::string&, std::string&);
bool test_https_post(const std::wstring&, INTERNET_PORT, const std::wstring&,
	const std::string&, const std::string&, const std::string&, std::string&, std::string&);
}
#define https_get test_https_get
#define https_post test_https_post
#define wmain voice_login_entry
#include "voice_login.cpp"
#undef wmain
#undef https_post
#undef https_get

namespace {
int failures = 0;
std::vector<std::string> calls;
std::string fail_at;
std::string enrollment_response;
std::string expected_ticket;
int exchange_count = 0;

void check(bool value, const char* text) {
	std::printf("%s: %s\n", value ? "PASS" : "FAIL", text);
	if (!value) ++failures;
}

bool record(const std::string& call, std::string& error) {
	calls.push_back(call);
	if (fail_at != call) return true;
	error = "simulated failure";
	return false;
}

void reset(const std::string& failure = {}) {
	calls.clear();
	fail_at = failure;
	exchange_count = 0;
}
}

namespace ticket_service {
bool test_https_post(const std::wstring&, INTERNET_PORT, const std::wstring& path,
	const std::string&, const std::string&, const std::string& body, std::string& response, std::string& error) {
	if (path == L"/account/api/oauth/token") {
		check(body.find("grant_type=password") != std::string::npos, "refresh uses the normal password login");
		if (!record("login", error)) return false;
		response = "{\"access_token\":\"test-access-token\"}";
		return true;
	}
	check(path == L"/enroll" && body == "{\"exchange_code\":\"enroll-code\"}",
		"voice enrollment redeems its own exchange code");
	if (!record("enroll", error)) return false;
	response = enrollment_response;
	return true;
}

bool test_https_get(const std::wstring&, INTERNET_PORT, const std::wstring& path,
	const std::string& headers, std::string& response, std::string& error) {
	check(path == L"/account/api/oauth/exchange" && headers == "Authorization: Bearer test-access-token\r\n",
		"exchange requests use the authenticated session");
	std::string call = ++exchange_count == 1 ? "enrollment-code" : "game-code";
	if (!record(call, error)) return false;
	response = exchange_count == 1 ? "{\"code\":\"enroll-code\"}" : "{\"code\":\"game-code\"}";
	return true;
}
}

int main() {
	char temp[MAX_PATH]{}, directory[MAX_PATH]{};
	if (!GetTempPathA(MAX_PATH, temp) || !GetTempFileNameA(temp, "vbl", 0, directory) ||
		!DeleteFileA(directory) || !CreateDirectoryA(directory, nullptr) || _putenv_s("LOCALAPPDATA", directory) != 0) {
		std::fprintf(stderr, "Could not isolate test files\n");
		return 1;
	}
	std::string error;
	check(save_login_credentials("test-user", "test-password", error), "synthetic login credentials are saved with DPAPI");
	std::vector<std::uint8_t> old_ticket(voice_relay::Ticket::encoded_size, 0);
	check(voice_relay::TicketStore::save(old_ticket, error), "expired ticket fixture is cached");
	expected_ticket.assign(voice_relay::Ticket::encoded_size, '\x11');
	enrollment_response = "{\"ticket\":\"" + std::string(voice_relay::Ticket::encoded_size * 2, '1') +
		"\",\"relay_key\":\"" + std::string(64, '2') + "\"}";
	reset();
	check(refresh_login(L"test.invalid", "Basic test", error), "automatic refresh renews both voice and game credentials");
	check(calls == std::vector<std::string>{"login", "enrollment-code", "enroll", "game-code"},
		"voice enrollment completes before the game exchange code is created");
	std::vector<std::uint8_t> bytes;
	check(voice_relay::TicketStore::load(bytes, error) && std::string(bytes.begin(), bytes.end()) == expected_ticket,
		"renewal replaces the expired voice ticket with the exact returned ticket");
	check(voice_relay::TicketStore::load(bytes, error, voice_relay::secure::enrolled_key_path()) &&
		bytes == std::vector<std::uint8_t>(32, 0x22), "renewal stores the matching transport key");
	check(voice_relay::TicketStore::load(bytes, error, game_exchange_code_path()) &&
		std::string(bytes.begin(), bytes.end()) == "game-code", "game login caches its separate exchange code");

	for (const std::string failure : {"login", "enrollment-code", "enroll", "game-code"}) {
		reset(failure);
		error.clear();
		check(!refresh_login(L"test.invalid", "Basic test", error) && error.find("simulated failure") != std::string::npos,
			"network failures are propagated rather than reported as success");
		check(calls.back() == failure, "refresh stops at the failed step");
	}
	reset();
	error.clear();
	enrollment_response = "{\"ticket\":\"bad\",\"relay_key\":\"" + std::string(64, '2') + "\"}";
	check(!refresh_login(L"test.invalid", "Basic test", error) && error.find("malformed ticket") != std::string::npos,
		"malformed enrollment is rejected before minting the game code");
	check(exchange_count == 1, "invalid enrollment never invalidates its code with a second exchange");

	for (const std::string& path : {username_path(), password_path(), game_exchange_code_path(),
		voice_relay::secure::enrolled_key_path(), voice_relay::TicketStore::default_path()})
		check(DeleteFileA(path.c_str()) != FALSE, "isolated credential file is removed");
	check(RemoveDirectoryA((std::string(directory) + "\\UT4VoiceClient").c_str()) != FALSE &&
		RemoveDirectoryA((std::string(directory) + "\\UT4VoiceRelay").c_str()) != FALSE &&
		RemoveDirectoryA(directory) != FALSE, "isolated test directories are removed");
	return failures ? 1 : 0;
}
