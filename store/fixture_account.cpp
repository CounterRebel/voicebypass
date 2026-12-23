// Synthetic account flow only: HTTP is replaced at compile time; storage is confined to a fixed fixture root.
#include <winsock2.h>
#include <ws2tcpip.h>
#include "../ticket_service/winhttp_request.h"
namespace ticket_service {
bool fixture_get(const std::wstring&, INTERNET_PORT, const std::wstring&, const std::string&, std::string&, std::string&);
bool fixture_post(const std::wstring&, INTERNET_PORT, const std::wstring&, const std::string&, const std::string&, const std::string&, std::string&, std::string&);
}
#define https_get fixture_get
#define https_post fixture_post
#define wmain disabled_fixture_legacy_entry
#include "../tools/voice_login.cpp"
#undef wmain
#undef https_get
#undef https_post
#include <appmodel.h>
#include <shlobj.h>
#include "store_build_config.h"

namespace {
int exchanges = 0;
bool fail_login = false;
std::wstring profile_path() {
 wchar_t path[MAX_PATH]{};
 if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PROFILE, nullptr, SHGFP_TYPE_CURRENT, path))) return {};
 return path;
}
std::wstring account_base() {
 UINT32 length = 0;
 const LONG status = GetCurrentPackageFullName(&length, nullptr);
 if (status == APPMODEL_ERROR_NO_PACKAGE) return STORE_EXTRACTED_FIXTURE_ROOT;
 if (status != ERROR_INSUFFICIENT_BUFFER) return {};
 const std::wstring profile = profile_path();
 return profile.empty() ? std::wstring() : profile + L"\\UT4VoiceStore-Synthetic-0.3";
}
const std::wstring base = account_base();
const std::wstring data = base + L"\\store-account-fixture";

bool plain_path(const std::wstring& path, bool directory, bool may_be_missing = false) {
 DWORD attr = GetFileAttributesW(path.c_str());
 if (attr == INVALID_FILE_ATTRIBUTES) return may_be_missing && GetLastError() == ERROR_FILE_NOT_FOUND;
 if ((attr & FILE_ATTRIBUTE_REPARSE_POINT) || !!(attr & FILE_ATTRIBUTE_DIRECTORY) != directory) return false;
 if (directory) return true;
 HANDLE h = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
 if (h == INVALID_HANDLE_VALUE) return false;
 BY_HANDLE_FILE_INFORMATION info{};
 bool ok = GetFileInformationByHandle(h, &info) && info.nNumberOfLinks == 1 && info.nFileSizeHigh == 0 && info.nFileSizeLow <= 65536;
 CloseHandle(h);
 return ok;
}
bool ancestors(const std::wstring& path) {
 if (path.size() < 4 || path[1] != L':' || path[2] != L'\\') return false;
 for (size_t i = 3; i < path.size(); ++i)
  if (path[i] == L'\\' && !plain_path(path.substr(0, i), true)) return false;
 return plain_path(path, true);
}
bool marker() {
 if (!ancestors(base)) return false;
 const std::wstring path = base + L"\\FIXTURE-ONLY.txt";
 if (!plain_path(path, false)) return false;
 HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
 if (h == INVALID_HANDLE_VALUE) return false;
 char buf[64]{}; DWORD n = 0;
 bool ok = ReadFile(h, buf, sizeof(buf), &n, nullptr) && std::string(buf, n) == "UT4-VOICE-DISPOSABLE-FIXTURE-ONLY\n";
 CloseHandle(h); return ok;
}
bool set_data_environment() {
 BOOL substituted = FALSE;
 int n = WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, data.c_str(), -1, nullptr, 0, nullptr, &substituted);
 if (!n || substituted) return false;
 std::string value(static_cast<size_t>(n), '\0');
 if (!WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, data.c_str(), -1, value.data(), n, nullptr, &substituted) || substituted) return false;
 return _putenv_s("LOCALAPPDATA", value.c_str()) == 0;
}
bool safe_data() {
 if (!marker() || !plain_path(data, true)) return false;
 for (const wchar_t* name : {L"UT4VoiceClient", L"UT4VoiceRelay"})
  if (!plain_path(data + L"\\" + name, true)) return false;
 for (const wchar_t* name : {L"UT4VoiceClient\\username.bin", L"UT4VoiceClient\\password.bin", L"UT4VoiceClient\\game-exchange-code.bin", L"UT4VoiceRelay\\relay-ticket.bin", L"UT4VoiceRelay\\relay-ticket.bin.transport-key", L"setup.ok", L"receipt.txt"})
  if (!plain_path(data + L"\\" + name, false, true)) return false;
 return set_data_environment();
}
int setup() {
 if (!marker() || !CreateDirectoryW(data.c_str(), nullptr)) return 1;
 if (!CreateDirectoryW((data + L"\\UT4VoiceClient").c_str(), nullptr) ||
	 !CreateDirectoryW((data + L"\\UT4VoiceRelay").c_str(), nullptr) || !safe_data()) return 1;
 std::string error;
 if (!save_login_credentials("fixture-user", "fixture-password", error)) return 1;
 HANDLE h = CreateFileW((data + L"\\setup.ok").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
 if (h == INVALID_HANDLE_VALUE) return 1;
 const char text[] = "synthetic setup complete\n"; DWORD written = 0;
 bool ok = WriteFile(h, text, sizeof(text)-1, &written, nullptr) && written == sizeof(text)-1;
 CloseHandle(h); return ok ? 0 : 1;
}
int child() {
 if (!safe_data()) return 1;
 std::string error, code; std::vector<std::uint8_t> ticket, key;
 if (!load_secret(code, game_exchange_code_path(), error) || code != "fixture-game-code" ||
	 !voice_relay::TicketStore::load(ticket, error) || ticket != std::vector<std::uint8_t>(voice_relay::Ticket::encoded_size, 0x11) ||
	 !voice_relay::TicketStore::load(key, error, voice_relay::secure::enrolled_key_path()) || key != std::vector<std::uint8_t>(32, 0x22)) return 1;
 HANDLE h = CreateFileW((data + L"\\receipt.txt").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
 if (h == INVALID_HANDLE_VALUE) return 1;
 UINT32 length = 0;
 bool packaged = GetCurrentPackageFullName(&length, nullptr) == ERROR_INSUFFICIENT_BUFFER;
 std::string receipt = "synthetic child read DPAPI game code, ticket and key\npackage_identity=" + std::string(packaged ? "yes\n" : "no\n");
 DWORD written = 0;
 bool ok = WriteFile(h, receipt.data(), static_cast<DWORD>(receipt.size()), &written, nullptr) && written == receipt.size();
 CloseHandle(h); return ok ? 0 : 1;
}
int launch_fixture(bool simulate_failure) {
 if (!safe_data()) return 1;
 fail_login = simulate_failure; exchanges = 0;
 std::string error;
 if (!refresh_login(L"fixture.invalid", "Basic fixture", error)) return 1;
 wchar_t exe[32768]{}; DWORD n = GetModuleFileNameW(nullptr, exe, ARRAYSIZE(exe));
 if (!n || n >= ARRAYSIZE(exe)) return 1;
 std::wstring command = L"\"" + std::wstring(exe, n) + L"\" --child";
 std::vector<wchar_t> args(command.begin(), command.end()); args.push_back(0);
 STARTUPINFOW si{sizeof(si)}; PROCESS_INFORMATION pi{};
 if (!CreateProcessW(exe, args.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return 1;
 CloseHandle(pi.hThread); WaitForSingleObject(pi.hProcess, INFINITE);
 DWORD result = 1; GetExitCodeProcess(pi.hProcess, &result); CloseHandle(pi.hProcess);
 if (result != 0 || !safe_data() || !voice_relay::TicketStore::clear(game_exchange_code_path())) return 1;
 return 0;
}
}
namespace ticket_service {
bool fixture_post(const std::wstring&, INTERNET_PORT, const std::wstring& path, const std::string&, const std::string&, const std::string& body, std::string& response, std::string& error) {
 if (path == L"/account/api/oauth/token" && body == "grant_type=password&username=fixture-user&password=fixture-password") {
  if (fail_login) { error = "simulated login failure"; return false; }
  response = "{\"access_token\":\"fixture-token\"}"; return true;
 }
 if (path == L"/enroll" && exchanges == 1 && body == "{\"exchange_code\":\"fixture-enroll-code\"}") {
  response = "{\"ticket\":\"" + std::string(voice_relay::Ticket::encoded_size * 2, '1') + "\",\"relay_key\":\"" + std::string(64, '2') + "\"}"; return true;
 }
 error = "unexpected fixture request"; return false;
}
bool fixture_get(const std::wstring&, INTERNET_PORT, const std::wstring& path, const std::string&, std::string& response, std::string& error) {
 if (path != L"/account/api/oauth/exchange" || exchanges >= 2) { error = "unexpected fixture exchange"; return false; }
 response = ++exchanges == 1 ? "{\"code\":\"fixture-enroll-code\"}" : "{\"code\":\"fixture-game-code\"}"; return true;
}
}
int wmain(int argc, wchar_t** argv) {
 if (argc != 2) return 1;
 if (!wcscmp(argv[1], L"--setup")) return setup();
 if (!wcscmp(argv[1], L"--launch")) return launch_fixture(false);
 if (!wcscmp(argv[1], L"--launch-fail")) return launch_fixture(true);
 if (!wcscmp(argv[1], L"--child")) return child();
 return 1;
}
