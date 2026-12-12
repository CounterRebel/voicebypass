// Real MasterClient implementation, using WinHTTP (built into Windows --
// no new third-party dependency, consistent with the rest of this project).
// Only main.cpp constructs this; enroll_test.cpp uses a fake instead.
#pragma once

#include "master_client.h"
#include "text_util.h"
#include <windows.h>
#include <winhttp.h>
#include <string>
#include <vector>

#pragma comment(lib, "winhttp.lib")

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
		if (!post(L"/account/api/oauth/token", "Authorization: " + basic_auth_value_ + "\r\n",
				"application/x-www-form-urlencoded", body, response, error))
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
		if (!get(L"/account/api/oauth/verify", "Authorization: Bearer " + access_token + "\r\n",
				response, error))
			return false;
		if (!json_string_field(response, "account_id", account_id_hex)) {
			error = "master server verify response had no account_id";
			return false;
		}
		return true;
	}

private:
	static std::string url_encode(const std::string& text) {
		static const char* hex = "0123456789ABCDEF";
		std::string out;
		out.reserve(text.size());
		for (unsigned char c : text) {
			if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
				c == '-' || c == '_' || c == '.' || c == '~') {
				out.push_back(static_cast<char>(c));
			} else {
				out.push_back('%');
				out.push_back(hex[c >> 4]);
				out.push_back(hex[c & 0x0F]);
			}
		}
		return out;
	}

	bool get(const std::wstring& path, const std::string& extra_headers, std::string& response,
		std::string& error) {
		return request(L"GET", path, extra_headers, std::string(), std::string(), response, error);
	}

	bool post(const std::wstring& path, const std::string& extra_headers, const std::string& content_type,
		const std::string& body, std::string& response, std::string& error) {
		return request(L"POST", path, extra_headers, content_type, body, response, error);
	}

	bool request(const std::wstring& method, const std::wstring& path, const std::string& extra_headers,
		const std::string& content_type, const std::string& body, std::string& response, std::string& error) {
		HINTERNET session = WinHttpOpen(L"UT4VoiceRelay-TicketService/1", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
			WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
		if (!session) { error = "WinHttpOpen failed: " + std::to_string(GetLastError()); return false; }
		// Keep the issuing service responsive: a hung upstream must not hang this service forever.
		WinHttpSetTimeouts(session, 5000, 5000, 5000, 5000);
		HINTERNET connection = WinHttpConnect(session, host_.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
		if (!connection) {
			error = "WinHttpConnect failed: " + std::to_string(GetLastError());
			WinHttpCloseHandle(session);
			return false;
		}
		HINTERNET request_handle = WinHttpOpenRequest(connection, method.c_str(), path.c_str(), nullptr,
			WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
		if (!request_handle) {
			error = "WinHttpOpenRequest failed: " + std::to_string(GetLastError());
			WinHttpCloseHandle(connection);
			WinHttpCloseHandle(session);
			return false;
		}
		std::wstring headers = widen(extra_headers);
		if (!content_type.empty())
			headers += L"Content-Type: " + widen(content_type) + L"\r\n";
		bool ok = WinHttpSendRequest(request_handle,
			headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
			headers.empty() ? 0 : static_cast<DWORD>(headers.size()),
			body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data()),
			static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()), 0);
		if (ok) ok = WinHttpReceiveResponse(request_handle, nullptr);
		DWORD status_code = 0;
		if (ok) {
			DWORD size = sizeof(status_code);
			WinHttpQueryHeaders(request_handle,
				WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
				&status_code, &size, WINHTTP_NO_HEADER_INDEX);
		}
		if (ok) {
			response.clear();
			for (;;) {
				DWORD available = 0;
				if (!WinHttpQueryDataAvailable(request_handle, &available)) { ok = false; break; }
				if (available == 0) break;
				// Bound total response size: the master server never needs to send more
				// than a small token/verify JSON body for this service's two calls.
				if (response.size() + available > 65536) { ok = false; error = "master server response too large"; break; }
				std::vector<char> buffer(available);
				DWORD read = 0;
				if (!WinHttpReadData(request_handle, buffer.data(), available, &read)) { ok = false; break; }
				response.append(buffer.data(), read);
			}
		}
		if (ok && error.empty() && status_code != 200) {
			ok = false;
			error = "master server returned HTTP " + std::to_string(status_code);
		}
		if (!ok && error.empty()) error = "request to master server failed: " + std::to_string(GetLastError());
		WinHttpCloseHandle(request_handle);
		WinHttpCloseHandle(connection);
		WinHttpCloseHandle(session);
		return ok;
	}

	static std::wstring widen(const std::string& text) {
		if (text.empty()) return std::wstring();
		int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
		std::wstring wide(static_cast<std::size_t>(length), L'\0');
		MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), length);
		return wide;
	}

	std::wstring host_;
	std::string basic_auth_value_;
};

} // namespace ticket_service
