// Real MasterClient implementation, using WinHTTP (built into Windows --
// no new third-party dependency, consistent with the rest of this project).
// Only main.cpp constructs this; enroll_test.cpp uses a fake instead.
#pragma once

#include "master_client.h"
#include "text_util.h"
#include "winhttp_request.h"
#include <windows.h>
#include <winhttp.h>
#include <string>

namespace ticket_service {

class WinHttpMasterClient : public MasterClient {
public:
	// host: e.g. L"master-ut4.timiimit.com" (the account/game API domain
	// from the client's own Engine.ini, not the marketing site). basic_auth_value:
	// the already base64-encoded "Basic <...>" header value for the UT4 game
	// client's public OAuth client credentials (see ticket_service/README.txt).
	WinHttpMasterClient(std::wstring host, std::string basic_auth_value)
		: host_(std::move(host)), basic_auth_value_(std::move(basic_auth_value)) {}

	bool redeem_exchange_code(const std::string& exchange_code, std::string& access_token,
		std::string& error) override {
		std::string body = "grant_type=exchange_code&exchange_code=" + url_encode(exchange_code);
		std::string response;
		if (!https_post(host_, INTERNET_DEFAULT_HTTPS_PORT, L"/account/api/oauth/token",
				"Authorization: " + basic_auth_value_ + "\r\n", "application/x-www-form-urlencoded",
				body, response, error))
			return false;
		if (!json_string_field(response, "access_token", access_token)) {
			error = "master server token response had no access_token";
			return false;
		}
		return true;
	}

	bool fetch_account_id(const std::string& access_token, std::string& account_id_hex,
		std::string& error) override {
		std::string response;
		if (!https_get(host_, INTERNET_DEFAULT_HTTPS_PORT, L"/account/api/oauth/verify",
				"Authorization: Bearer " + access_token + "\r\n", response, error))
			return false;
		if (!json_string_field(response, "account_id", account_id_hex)) {
			error = "master server verify response had no account_id";
			return false;
		}
		return true;
	}

private:
	std::wstring host_;
	std::string basic_auth_value_;
};

} // namespace ticket_service
