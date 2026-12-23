#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <appmodel.h>
#include <shlobj.h>
#include <shellapi.h>
#include <string>

static std::wstring known_folder(REFKNOWNFOLDERID id) {
#ifdef PROBE_HOST_TEST
    wchar_t root[32768];
    DWORD size = GetEnvironmentVariableW(L"UT4_PROBE_TEST_ROOT", root, 32768);
    if (!size || size >= 32768) return L"";
    return std::wstring(root) + (IsEqualGUID(id, FOLDERID_LocalAppData) ? L"\\local" : L"\\profile");
#else
	PWSTR value = nullptr;
	if (FAILED(SHGetKnownFolderPath(id, 0, nullptr, &value))) return L"";
	std::wstring result(value);
	CoTaskMemFree(value);
	return result;
#endif
}

static DWORD read_file(const std::wstring& path, std::string& value) {
	HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE) return GetLastError();
	char buffer[256]; DWORD length = 0;
	BOOL ok = ReadFile(file, buffer, sizeof(buffer), &length, nullptr);
	DWORD error = ok ? ERROR_SUCCESS : GetLastError();
	CloseHandle(file);
	if (ok) value.assign(buffer, length);
	return error;
}

static DWORD create_file(const std::wstring& path, const std::string& value) {
	HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE) return GetLastError();
	DWORD length = 0;
	BOOL ok = WriteFile(file, value.data(), static_cast<DWORD>(value.size()), &length, nullptr);
	DWORD error = ok ? (length == value.size() ? ERROR_SUCCESS : ERROR_WRITE_FAULT) : GetLastError();
	CloseHandle(file);
	return error;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
	int argc = 0;
	LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	if (!argv) return 2;
	std::wstring id = argc == 3 && std::wstring(argv[1]) == L"--run" ? argv[2] : L"";
	LocalFree(argv);
	if (id.size() != 32 || id.find_first_not_of(L"0123456789abcdef") != std::wstring::npos) return 2;
	const std::wstring local = known_folder(FOLDERID_LocalAppData);
	const std::wstring profile = known_folder(FOLDERID_Profile);
	if (local.empty() || profile.empty()) return 3;
	const std::wstring folder = local + L"\\UT4VoiceVisibilityProbe\\" + id;
	const std::wstring report = profile + L"\\UT4VoiceVisibilityProbeResults\\" + id;
	std::string token; for (wchar_t ch : id) token.push_back(static_cast<char>(ch));
	std::string value;
	DWORD readError = read_file(folder + L"\\external-sentinel.txt", value);
	DWORD writeError = create_file(folder + L"\\packaged-sentinel.txt", "packaged:" + token);
	UINT32 length = 0;
	LONG identityError = GetCurrentPackageFullName(&length, nullptr);
	std::string identity;
	if (identityError == ERROR_INSUFFICIENT_BUFFER) {
		std::wstring fullName(length, L'\0');
		identityError = GetCurrentPackageFullName(&length, &fullName[0]);
		if (identityError == ERROR_SUCCESS) {
			fullName.resize(length - 1);
			for (wchar_t ch : fullName) identity.push_back(static_cast<char>(ch));
		}
	}
	std::string result = "run=" + token + "\r\npackage=" + identity + "\r\nidentity_error=" + std::to_string(identityError) +
		"\r\nexternal_read_error=" + std::to_string(readError) + "\r\nexternal_content_match=" +
		(readError == ERROR_SUCCESS && value == "external:" + token ? "true" : "false") +
		"\r\npackaged_write_error=" + std::to_string(writeError) + "\r\n";
	std::wstring pending = report + L"\\packaged-result.pending";
	if (create_file(pending, result) != ERROR_SUCCESS) return 4;
	if (!MoveFileW(pending.c_str(), (report + L"\\packaged-result.txt").c_str())) return 5;
	return 0;
}
