#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <appmodel.h>
#include <shlobj.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include "../../relay/ticket.h"

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
 int argc = 0;
 LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
 if (!argv) return 1;
 std::wstring id = argc == 3 && std::wstring(argv[1]) == L"--run" ? argv[2] : L"";
 LocalFree(argv);
 if (id.size() != 32 || id.find_first_not_of(L"0123456789abcdef") != std::wstring::npos) return 2;
 PWSTR profile = nullptr;
 if (FAILED(SHGetKnownFolderPath(FOLDERID_Profile, 0, nullptr, &profile))) return 3;
 std::wstring folder = std::wstring(profile) + L"\\UT4VoiceReverseDpapiProbe\\" + id;
 CoTaskMemFree(profile);
 BOOL substituted = FALSE;
 int size = WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, folder.c_str(), -1, nullptr, 0, nullptr, &substituted);
 if (!size || substituted) return 4;
 std::string path(static_cast<size_t>(size), '\0');
 if (!WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, folder.c_str(), -1, &path[0], size, nullptr, &substituted) || substituted) return 4;
 path.pop_back();
 UINT32 length = 0;
 LONG identity = GetCurrentPackageFullName(&length, nullptr);
 std::wstring package;
 if (identity == ERROR_INSUFFICIENT_BUFFER) {
  package.resize(length);
  identity = GetCurrentPackageFullName(&length, &package[0]);
  if (identity == ERROR_SUCCESS) package.resize(length - 1);
 }
 std::vector<std::uint8_t> ticket, key;
 std::string error;
 bool ticket_ok = voice_relay::TicketStore::load(ticket, error, path + "\\ticket.bin") && ticket == std::vector<std::uint8_t>(voice_relay::Ticket::encoded_size, 0x11);
 bool key_ok = voice_relay::TicketStore::load(key, error, path + "\\key.bin") && key == std::vector<std::uint8_t>(32, 0x22);
 if (!ticket.empty()) SecureZeroMemory(ticket.data(), ticket.size());
 if (!key.empty()) SecureZeroMemory(key.data(), key.size());
 std::string package_ascii;
 for (wchar_t c : package) { if (c > 127) return 5; package_ascii.push_back(static_cast<char>(c)); }
 std::string token;
 for (wchar_t c : id) token.push_back(static_cast<char>(c));
 std::string result = "run=" + token + "\r\npackage=" + package_ascii + "\r\nidentity_error=" + std::to_string(identity) + "\r\nticket=" + (ticket_ok ? "yes" : "no") + "\r\nkey=" + (key_ok ? "yes" : "no") + "\r\n";
 std::wstring output = folder + L"\\result.txt";
 HANDLE file = CreateFileW(output.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
 if (file == INVALID_HANDLE_VALUE) return 6;
 DWORD written = 0;
 BOOL ok = WriteFile(file, result.data(), static_cast<DWORD>(result.size()), &written, nullptr);
 BOOL closed = CloseHandle(file);
 return ok && closed && written == result.size() ? 0 : 7;
}
