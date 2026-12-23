// Read-only external DPAPI check; never accepts arbitrary files or credentials.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <appmodel.h>
#include <shlobj.h>
#include <cstdio>
#include <string>
#include <vector>
#include "../relay/ticket.h"

namespace {
struct Handles {
 std::vector<HANDLE> values;
 ~Handles() { for (HANDLE h : values) CloseHandle(h); }
};

bool hold_path(const std::wstring& path, bool directory, Handles& handles, HANDLE* output = nullptr) {
 DWORD share = directory ? FILE_SHARE_READ | FILE_SHARE_WRITE : FILE_SHARE_READ;
 HANDLE h = CreateFileW(path.c_str(), directory ? FILE_READ_ATTRIBUTES : GENERIC_READ, share, nullptr,
						OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | (directory ? FILE_FLAG_BACKUP_SEMANTICS : 0), nullptr);
 if (h == INVALID_HANDLE_VALUE) {
  std::fwprintf(stderr, L"ERROR: cannot open fixture path (Win32 %lu): %ls\n", GetLastError(), path.c_str());
  return false;
 }
 BY_HANDLE_FILE_INFORMATION info{};
 bool ok = GetFileType(h) == FILE_TYPE_DISK && GetFileInformationByHandle(h, &info) && !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
	 !!(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == directory &&
	 (directory || (info.nNumberOfLinks == 1 && info.nFileSizeHigh == 0 && info.nFileSizeLow <= 65536));
 if (!ok) { std::fwprintf(stderr, L"ERROR: unsafe linked, non-regular or oversized fixture path: %ls\n", path.c_str()); CloseHandle(h); return false; }
 handles.values.push_back(h);
 if (output) *output = h;
 return true;
}
bool hold_directories(const std::wstring& path, Handles& handles) {
 if (path.size() < 4 || path[1] != L':' || path[2] != L'\\') return false;
 for (size_t i = 3; i < path.size(); ++i)
  if (path[i] == L'\\' && !hold_path(path.substr(0, i), true, handles)) return false;
 return hold_path(path, true, handles);
}
bool expect_text(const std::wstring& path, const std::string& expected, Handles& handles) {
 HANDLE h = nullptr;
 if (!hold_path(path, false, handles, &h)) return false;
 char bytes[256]{}; DWORD read = 0;
 if (!ReadFile(h, bytes, sizeof(bytes), &read, nullptr) || std::string(bytes, read) != expected) {
  std::fwprintf(stderr, L"ERROR: fixture marker or receipt content mismatch: %ls\n", path.c_str()); return false;
 }
 return true;
}
bool narrow(const std::wstring& input, std::string& out) {
 BOOL substituted = FALSE;
 int n = WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, input.c_str(), -1, nullptr, 0, nullptr, &substituted);
 if (!n || substituted) return false;
 out.resize(static_cast<size_t>(n));
 if (!WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, input.c_str(), -1, &out[0], n, nullptr, &substituted) || substituted) return false;
 out.resize(static_cast<size_t>(n - 1)); return true;
}
}
int wmain(int argc, wchar_t** argv) {
 UINT32 length = 0;
 if (GetCurrentPackageFullName(&length, nullptr) != APPMODEL_ERROR_NO_PACKAGE) {
  std::fprintf(stderr, "ERROR: helper must run as an unpackaged process.\n"); return 1;
 }
 if (argc != 2) { std::fprintf(stderr, "ERROR: provide exactly the fixed synthetic fixture directory.\n"); return 1; }
#ifdef STORE_EXTERNAL_TEST_ROOT
 const std::wstring expected = STORE_EXTERNAL_TEST_ROOT;
 const std::string receipt = "synthetic child read DPAPI game code, ticket and key\npackage_identity=no\n";
#else
 wchar_t profile[MAX_PATH]{};
 if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PROFILE, nullptr, SHGFP_TYPE_CURRENT, profile))) {
  std::fprintf(stderr, "ERROR: cannot resolve current Windows profile.\n"); return 1;
 }
 const std::wstring expected = std::wstring(profile) + L"\\UT4VoiceStore-Synthetic-0.3";
 const std::string receipt = "synthetic child read DPAPI game code, ticket and key\npackage_identity=yes\n";
#endif
 // The caller must pass the exact non-canonicalizable path, not a path to any chosen data.
 if (_wcsicmp(argv[1], expected.c_str()) != 0) {
  std::fwprintf(stderr, L"ERROR: fixture must be exactly %ls\n", expected.c_str()); return 1;
 }
 Handles handles;
 const std::wstring data = expected + L"\\store-account-fixture";
 const std::wstring relay = data + L"\\UT4VoiceRelay";
 if (!hold_directories(expected, handles) ||
	 !expect_text(expected + L"\\FIXTURE-ONLY.txt", "UT4-VOICE-DISPOSABLE-FIXTURE-ONLY\n", handles) ||
	 !hold_path(data, true, handles) ||
	 !expect_text(data + L"\\setup.ok", "synthetic setup complete\n", handles) ||
	 !expect_text(data + L"\\receipt.txt", receipt, handles) || !hold_path(relay, true, handles)) return 1;
 const std::wstring ticket_path = relay + L"\\relay-ticket.bin";
 const std::wstring key_path = relay + L"\\relay-ticket.bin.transport-key";
 if (!hold_path(ticket_path, false, handles) || !hold_path(key_path, false, handles)) return 1;
 std::string ticket_file, key_file;
 if (!narrow(ticket_path, ticket_file) || !narrow(key_path, key_file)) {
  std::fprintf(stderr, "ERROR: fixture path cannot be represented losslessly by the production TicketStore ANSI API.\n"); return 1;
 }
 std::vector<std::uint8_t> ticket, key; std::string error;
 if (!voice_relay::TicketStore::load(ticket, error, ticket_file)) {
  std::fprintf(stderr, "ERROR: cannot decrypt synthetic ticket via TicketStore: %s\n", error.c_str()); return 1;
 }
 if (!voice_relay::TicketStore::load(key, error, key_file)) {
  std::fprintf(stderr, "ERROR: cannot decrypt synthetic key via TicketStore: %s\n", error.c_str()); return 1;
 }
 const bool ticket_ok = ticket == std::vector<std::uint8_t>(voice_relay::Ticket::encoded_size, 0x11);
 const bool key_ok = key == std::vector<std::uint8_t>(32, 0x22);
 if (!ticket.empty()) SecureZeroMemory(ticket.data(), ticket.size());
 if (!key.empty()) SecureZeroMemory(key.data(), key.size());
 if (!ticket_ok || !key_ok) { std::fprintf(stderr, "ERROR: decrypted fixture ticket or key is not the expected synthetic value.\n"); return 1; }
 std::printf("PASS: unpackaged process read and DPAPI-decrypted the exact synthetic ticket and key.\n");
 return 0;
}
