#pragma once

#include "..\relay\ticket.h"
#include <windows.h>
#include <dpapi.h>
#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace stub_sdk {

class LaunchCredentials {
public:
    enum class Mode { legacy, disabled, session, invalid };

    LaunchCredentials() { load(); }
    LaunchCredentials(const LaunchCredentials&) = delete;
    LaunchCredentials& operator=(const LaunchCredentials&) = delete;
    ~LaunchCredentials() {
        if (!ticket.empty()) SecureZeroMemory(ticket.data(), ticket.size());
        SecureZeroMemory(key.data(), key.size());
    }

    Mode mode = Mode::invalid;
    std::vector<std::uint8_t> ticket;
    voice_relay::secure::Key key{};
    std::string error;

private:
    static bool env(const wchar_t* name, bool& present, std::wstring& value) {
        SetLastError(ERROR_SUCCESS);
        DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
        if (!n) {
            DWORD code = GetLastError();
            present = code != ERROR_ENVVAR_NOT_FOUND;
            return code == ERROR_ENVVAR_NOT_FOUND || code == ERROR_SUCCESS;
        }
        present = true;
        if (n > 32767) return false;
        std::vector<wchar_t> buffer(n);
        DWORD got = GetEnvironmentVariableW(name, buffer.data(), n);
        if (!got || got >= n) return false;
        value.assign(buffer.data(), got);
        return true;
    }
    void load() {
        bool haveMode = false, havePath = false;
        std::wstring selected, path;
        if (!env(L"NCP_CONVERGENCE_MODE", haveMode, selected) ||
            !env(L"NCP_CONVERGENCE_SESSION_FILE", havePath, path)) {
            error = "invalid credential environment"; return;
        }
        if (!haveMode && !havePath) { mode = Mode::legacy; return; }
        if (haveMode && selected == L"disabled") { mode = Mode::disabled; return; }
        if (!haveMode || selected != L"session" || !havePath || path.empty()) {
            error = "invalid credential mode or missing session file"; return;
        }
        const bool drive = path.size() >= 3 && ((path[0] >= L'A' && path[0] <= L'Z') ||
            (path[0] >= L'a' && path[0] <= L'z')) && path[1] == L':' &&
            (path[2] == L'\\' || path[2] == L'/');
        const bool unc = path.size() > 2 && path[0] == L'\\' && path[1] == L'\\' &&
            path[2] != L'?' && path[2] != L'.';
        if (!drive && !unc) { error = "session path must be absolute"; return; }
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (file == INVALID_HANDLE_VALUE) { error = "cannot open session file"; return; }
        LARGE_INTEGER size{};
        bool ok = GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart <= 65536;
        std::vector<std::uint8_t> encrypted(ok ? static_cast<std::size_t>(size.QuadPart) : 0);
        DWORD got = 0;
        if (ok) ok = ReadFile(file, encrypted.data(), static_cast<DWORD>(encrypted.size()), &got, nullptr) && got == encrypted.size();
        CloseHandle(file);
        if (!ok) { error = "invalid session file"; return; }
        DATA_BLOB input{static_cast<DWORD>(encrypted.size()), encrypted.data()}, output{};
        if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)) {
            error = "cannot decrypt session file"; return;
        }
        const unsigned char magic[] = {'N','C','P','V','O','I','C','E',1};
        ok = output.cbData == 98 && std::equal(std::begin(magic), std::end(magic), output.pbData) &&
            output.pbData[9] == voice_relay::Ticket::version &&
            voice_relay::detail::read_be64(output.pbData + 26) > voice_relay::unix_time_now();
        if (ok) {
            ticket.assign(output.pbData + 9, output.pbData + 66);
            std::copy_n(output.pbData + 66, key.size(), key.begin());
            mode = Mode::session;
        } else error = "invalid or expired session credentials";
        if (output.pbData) { SecureZeroMemory(output.pbData, output.cbData); LocalFree(output.pbData); }
    }
};

inline const LaunchCredentials& process_launch_credentials() {
    static const LaunchCredentials credentials;
    return credentials;
}

} // namespace stub_sdk
