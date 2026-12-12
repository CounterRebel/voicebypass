// Minimal synchronous HTTPS request helper shared by anything in this
// project that needs to call a JSON HTTP API from native code: the
// ticket-issuing service's own calls to UT4MasterServer
// (winhttp_master_client.h) and tools/voice_login.cpp's calls to both
// UT4MasterServer and this project's own ticket-issuing service. Built on
// WinHTTP (built into Windows -- no new third-party dependency).
#pragma once

#include <windows.h>
#include <winhttp.h>
#include <string>
#include <vector>

#pragma comment(lib, "winhttp.lib")

namespace ticket_service {

inline std::wstring widen_utf8(const std::string& text) {
	if (text.empty()) return std::wstring();
	int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
	std::wstring wide(static_cast<std::size_t>(length), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), length);
	return wide;
}

inline std::string url_encode(const std::string& text) {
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

// Issues one blocking, always-TLS HTTPS request and reads a bounded response
// body. extra_headers/content_type/body/response are all UTF-8. Returns
// false (with error set) on any transport failure or a non-200 response, so
// callers never have to separately check status_code themselves.
inline bool https_request(const std::wstring& host, INTERNET_PORT port, const std::wstring& method,
	const std::wstring& path, const std::string& extra_headers, const std::string& content_type,
	const std::string& body, std::string& response, std::string& error) {
	HINTERNET session = WinHttpOpen(L"UT4VoiceRelay/1", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
		WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	if (!session) { error = "WinHttpOpen failed: " + std::to_string(GetLastError()); return false; }
	// A hung remote endpoint must not hang the caller forever.
	WinHttpSetTimeouts(session, 5000, 5000, 5000, 5000);
	HINTERNET connection = WinHttpConnect(session, host.c_str(), port, 0);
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
	std::wstring headers = widen_utf8(extra_headers);
	if (!content_type.empty()) headers += L"Content-Type: " + widen_utf8(content_type) + L"\r\n";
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
			// Bounded: none of this project's calls ever need more than a small JSON body.
			if (response.size() + available > 65536) { ok = false; error = "response too large"; break; }
			std::vector<char> buffer(available);
			DWORD read = 0;
			if (!WinHttpReadData(request_handle, buffer.data(), available, &read)) { ok = false; break; }
			response.append(buffer.data(), read);
		}
	}
	if (ok && error.empty() && status_code != 200) {
		ok = false;
		error = "server returned HTTP " + std::to_string(status_code);
	}
	if (!ok && error.empty()) error = "request failed: " + std::to_string(GetLastError());
	WinHttpCloseHandle(request_handle);
	WinHttpCloseHandle(connection);
	WinHttpCloseHandle(session);
	return ok;
}

inline bool https_get(const std::wstring& host, INTERNET_PORT port, const std::wstring& path,
	const std::string& extra_headers, std::string& response, std::string& error) {
	return https_request(host, port, L"GET", path, extra_headers, std::string(), std::string(), response, error);
}

inline bool https_post(const std::wstring& host, INTERNET_PORT port, const std::wstring& path,
	const std::string& extra_headers, const std::string& content_type, const std::string& body,
	std::string& response, std::string& error) {
	return https_request(host, port, L"POST", path, extra_headers, content_type, body, response, error);
}

} // namespace ticket_service
