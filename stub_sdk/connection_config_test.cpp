#include "connection_config.h"
#include <cstdio>

int main() {
	wchar_t temp[MAX_PATH]{}, path[MAX_PATH]{};
	if (!GetTempPathW(MAX_PATH, temp) || !GetTempFileNameW(temp, L"vbc", 0, path)) return 1;
	int failures = 0;
	auto check = [&](bool condition, const char* message) {
		std::printf("%s: %s\n", condition ? "PASS" : "FAIL", message);
		if (!condition) ++failures;
	};
	stub_sdk::ConnectionConfig config;
	std::string error;
	check(DeleteFileW(path) && stub_sdk::read_connection_config(path, config, error) &&
		config.host == "127.0.0.1" && config.port == 52020, "missing file retains defaults");
	check(WritePrivateProfileStringW(L"Connection", L"relay_host", L"relay.example.org", path) &&
		WritePrivateProfileStringW(L"Connection", L"relay_port", L"12345", path) &&
		stub_sdk::read_connection_config(path, config, error) &&
		config.host == "relay.example.org" && config.port == 12345, "configured endpoint is read");
	check(WritePrivateProfileStringW(L"Connection", L"relay_port", L"65536", path) &&
		!stub_sdk::read_connection_config(path, config, error), "invalid port is rejected");
	check(WritePrivateProfileStringW(L"Connection", L"relay_port", L"1234", path) &&
		WritePrivateProfileStringW(L"Connection", L"relay_host", L"invalid host", path) &&
		!stub_sdk::read_connection_config(path, config, error), "invalid host is rejected");
	check(DeleteFileW(path) != FALSE, "fixture removed");
	return failures ? 1 : 0;
}
