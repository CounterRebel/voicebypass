#pragma once
#include <windows.h>
#include <cstdint>
#include <cstdlib>
#include <cwchar>
#include <string>

namespace stub_sdk {
struct ConnectionConfig {
	std::string host = "127.0.0.1";
	std::uint16_t port = 52020;
};

inline bool connection_config_path(std::wstring& path, std::string& error) {
	DWORD size = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
	if (size == 0) {
		error = "LOCALAPPDATA is unavailable for voice configuration";
		return false;
	}
	path.assign(size, L'\0');
	DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", &path[0], size);
	if (length == 0 || length >= size) {
		error = "could not resolve voice configuration directory";
		return false;
	}
	path.resize(length);
	path += L"\\UT4VoiceRelay\\connection.ini";
	return true;
}

inline bool read_connection_config(const std::wstring& path, ConnectionConfig& config, std::string& error) {
	DWORD attributes = GetFileAttributesW(path.c_str());
	if (attributes == INVALID_FILE_ATTRIBUTES) {
		DWORD code = GetLastError();
		if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND) return true;
		error = "cannot inspect voice connection configuration";
		return false;
	}
	if (attributes & FILE_ATTRIBUTE_DIRECTORY) {
		error = "voice connection configuration is a directory";
		return false;
	}
	wchar_t host[256]{}, port[16]{};
	DWORD host_length = GetPrivateProfileStringW(L"Connection", L"relay_host", L"", host, 256, path.c_str());
	DWORD port_length = GetPrivateProfileStringW(L"Connection", L"relay_port", L"", port, 16, path.c_str());
	if (host_length == 0 || host_length >= 255 || port_length == 0 || port_length >= 15) {
		error = "voice connection configuration requires relay_host and relay_port";
		return false;
	}
	for (DWORD i = 0; i < host_length; ++i) {
		const wchar_t c = host[i];
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
			(c >= '0' && c <= '9') || c == '.' || c == '-')) {
			error = "invalid relay host in voice connection configuration";
			return false;
		}
	}
	for (DWORD i = 0; i < port_length; ++i) {
		if (port[i] < '0' || port[i] > '9') {
			error = "invalid relay port in voice connection configuration";
			return false;
		}
	}
	unsigned long parsed = std::wcstoul(port, nullptr, 10);
	if (parsed == 0 || parsed > 65535) {
		error = "invalid relay port in voice connection configuration";
		return false;
	}
	config.host.clear();
	for (DWORD i = 0; i < host_length; ++i) config.host.push_back(static_cast<char>(host[i]));
	config.port = static_cast<std::uint16_t>(parsed);
	return true;
}
}
