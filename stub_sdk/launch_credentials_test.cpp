#include "launch_credentials.h"
#include <cstdio>

#pragma comment(lib, "crypt32.lib")

int main(int argc, char** argv) {
    using stub_sdk::LaunchCredentials;
    if (argc == 2 && std::string(argv[1]) == "interop") {
        const auto& value = stub_sdk::process_launch_credentials();
        std::vector<std::uint8_t> expected(57, 0x55);
        expected[0] = 1;
        std::fill(expected.begin() + 1, expected.begin() + 17, std::uint8_t{0x42});
        const std::uint64_t expiry = 4102444800ULL;
        for (int i = 0; i < 8; ++i) expected[17 + i] = static_cast<std::uint8_t>(expiry >> (56 - 8 * i));
        const bool ok = value.mode == LaunchCredentials::Mode::session && value.ticket == expected &&
            std::all_of(value.key.begin(), value.key.end(), [](std::uint8_t b) { return b == 0x19; });
        std::printf("%s: cross-process launcher DPAPI fixture\n", ok ? "PASS" : "FAIL");
        return ok ? 0 : 1;
    }
    if (argc != 1) return 2;
    int failures = 0;
    auto check = [&](bool ok, const char* text) {
        std::printf("%s: %s\n", ok ? "PASS" : "FAIL", text);
        if (!ok) ++failures;
    };
    wchar_t cwd[32768]{};
    if (!GetCurrentDirectoryW(static_cast<DWORD>(std::size(cwd)), cwd)) return 1;
    const std::wstring path = std::wstring(cwd) + L"\\launch-credentials-test-\u00e9.bin";
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
        std::fprintf(stderr, "test file already exists\n"); return 1;
    }
    auto write = [&](const std::vector<std::uint8_t>& bytes, bool protect) {
        DATA_BLOB input{static_cast<DWORD>(bytes.size()), const_cast<BYTE*>(bytes.data())}, output{};
        if (protect && !CryptProtectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)) return false;
        HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        DWORD written = 0;
        bool ok = file != INVALID_HANDLE_VALUE && WriteFile(file, protect ? output.pbData : input.pbData,
            protect ? output.cbData : input.cbData, &written, nullptr) && written == (protect ? output.cbData : input.cbData);
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        if (output.pbData) LocalFree(output.pbData);
        return ok;
    };
    SetEnvironmentVariableW(L"NCP_CONVERGENCE_MODE", nullptr);
    SetEnvironmentVariableW(L"NCP_CONVERGENCE_SESSION_FILE", nullptr);
    check(LaunchCredentials().mode == LaunchCredentials::Mode::legacy, "absent variables preserve standalone mode");
    SetEnvironmentVariableW(L"NCP_CONVERGENCE_SESSION_FILE", L"relative.bin");
    check(LaunchCredentials().mode == LaunchCredentials::Mode::invalid, "path without mode rejected");
    SetEnvironmentVariableW(L"NCP_CONVERGENCE_MODE", L"disabled");
    check(LaunchCredentials().mode == LaunchCredentials::Mode::disabled, "disabled overrides stale path");
    SetEnvironmentVariableW(L"NCP_CONVERGENCE_MODE", L"unknown");
    check(LaunchCredentials().mode == LaunchCredentials::Mode::invalid, "unknown mode rejected");
    SetEnvironmentVariableW(L"NCP_CONVERGENCE_MODE", L"session");
    check(LaunchCredentials().mode == LaunchCredentials::Mode::invalid, "relative path rejected");
    SetEnvironmentVariableW(L"NCP_CONVERGENCE_SESSION_FILE", path.c_str());
    check(LaunchCredentials().mode == LaunchCredentials::Mode::invalid, "missing file rejected");
    std::vector<std::uint8_t> payload(98, 0);
    const char magic[] = "NCPVOICE";
    std::copy_n(magic, 8, payload.begin());
    payload[8] = 1; payload[9] = voice_relay::Ticket::version;
    std::fill(payload.begin() + 10, payload.begin() + 26, std::uint8_t{5});
    const auto expiry = voice_relay::unix_time_now() + 60;
    for (int i = 0; i < 8; ++i) payload[26 + i] = static_cast<std::uint8_t>(expiry >> (56 - 8 * i));
    std::fill(payload.begin() + 66, payload.end(), std::uint8_t{17});
    check(write(payload, false) && LaunchCredentials().mode == LaunchCredentials::Mode::invalid, "plaintext file rejected");
    check(write(payload, true), "protected session fixture written");
    LaunchCredentials loaded;
    check(loaded.mode == LaunchCredentials::Mode::session && loaded.ticket.size() == 57 &&
        loaded.key[0] == 17 && loaded.key[31] == 17, "protected Unicode-path pair loaded together");
    const auto& singleton = stub_sdk::process_launch_credentials();
    SetEnvironmentVariableW(L"NCP_CONVERGENCE_MODE", L"disabled");
    check(singleton.mode == LaunchCredentials::Mode::session &&
        stub_sdk::process_launch_credentials().mode == LaunchCredentials::Mode::session,
        "process credentials remain fixed after environment changes");
    SetEnvironmentVariableW(L"NCP_CONVERGENCE_MODE", L"session");
    payload[8] = 2;
    check(write(payload, true) && LaunchCredentials().mode == LaunchCredentials::Mode::invalid, "unknown format version rejected");
    payload[8] = 1;
    std::fill(payload.begin() + 26, payload.begin() + 34, std::uint8_t{0});
    check(write(payload, true) && LaunchCredentials().mode == LaunchCredentials::Mode::invalid, "expired ticket rejected");
    payload.pop_back();
    check(write(payload, true) && LaunchCredentials().mode == LaunchCredentials::Mode::invalid, "truncated pair rejected");
    check(DeleteFileW(path.c_str()) != FALSE, "test fixture removed");
    SetEnvironmentVariableW(L"NCP_CONVERGENCE_MODE", nullptr);
    SetEnvironmentVariableW(L"NCP_CONVERGENCE_SESSION_FILE", nullptr);
    return failures ? 1 : 0;
}
