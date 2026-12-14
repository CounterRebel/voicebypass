// Build: cl /nologo /EHsc /std:c++17 /DUNICODE /D_UNICODE tools\client_update_test.cpp /Fe:build\client_update_test.exe
// Run: build\client_update_test.exe dist\UT4VoiceClient-GUI
#define wWinMain installer_entry
#include "voice_client_gui_installer.cpp"
#undef wWinMain
#include <filesystem>
#include <cstdio>
namespace fs = std::filesystem;

namespace {
int failures = 0;
void check(bool value, const char* text) {
	std::printf("%s: %s\n", value ? "PASS" : "FAIL", text);
	if (!value) ++failures;
}
void write_old(const fs::path& path) {
	fs::create_directories(path.parent_path());
	std::ofstream(path, std::ios::binary) << "previous-file";
}
bool is_old(const fs::path& path) {
	std::ifstream input(path, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(input), {}) == "previous-file";
}
bool equal(const fs::path& left, const fs::path& right) {
	std::vector<BYTE> first, second;
	return client_update::read_file(left.wstring(), first) && client_update::read_file(right.wstring(), second) && first == second;
}
}
int wmain(int argc, wchar_t** argv) {
	if (argc != 2) return 2;
	const fs::path package = fs::absolute(argv[1]);
	std::wstring error;
	check(client_update::verify_package(package.wstring(), error), "native installer verifies the publisher signature and every payload hash");
	wchar_t temp[MAX_PATH]{}, unique[MAX_PATH]{};
	if (!GetTempPathW(MAX_PATH, temp) || !GetTempFileNameW(temp, L"vbu", 0, unique) || !DeleteFileW(unique)) return 2;
	const fs::path scratch(unique);
	fs::create_directory(scratch);
	const fs::path root = scratch / L"Game";
	g_user_local_app_data = (scratch / L"User").wstring();
	const fs::path client = fs::path(g_user_local_app_data) / L"UT4VoiceClient";
	const fs::path proxy = root / L"Engine\\Binaries\\Win64\\version.dll";
	const fs::path sdk = root / L"UnrealTournament\\Plugins\\NotForLicensees\\Vivox\\Binaries\\Win64\\vivoxsdk_x64.dll";
	std::vector<fs::path> targets{proxy, sdk};
	for (const auto& name : {L"voice_login.exe", L"Start-UT4Voice.ps1", L"client-release.json", L"client-release.p7s"})
		targets.push_back(client / name);
	for (const auto& path : targets) write_old(path);
	const fs::path credential = client / L"password.bin";
	write_old(credential);

	HANDLE locked = CreateFileW(sdk.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
	check(locked != INVALID_HANDLE_VALUE, "lock a disposable game DLL to simulate a running game");
	check(!apply_client_update(root.wstring(), package.wstring(), error), "locked game DLL rejects the update");
	if (locked != INVALID_HANDLE_VALUE) CloseHandle(locked);
	for (const auto& path : targets) check(is_old(path), "failed update rolls back all previously replaced files");
	check(is_old(credential), "failed update preserves account credentials");

	error.clear();
	check(apply_client_update(root.wstring(), package.wstring(), error), "update succeeds after the disposable DLL is unlocked");
	for (const auto& path : targets) check(equal(path, package / path.filename()), "installed file exactly matches its signed payload");
	check(is_old(credential), "successful update preserves account credentials");

	const fs::path modified = scratch / L"ModifiedPackage";
	fs::create_directory(modified);
	for (const auto& entry : fs::directory_iterator(package)) {
		if (entry.is_regular_file()) fs::copy_file(entry.path(), modified / entry.path().filename());
	}
	std::ofstream(modified / L"voice_login.exe", std::ios::binary | std::ios::app) << "tampered";
	error.clear();
	check(!client_update::verify_package(modified.wstring(), error), "modified executable is rejected before elevated installation");
	check(!apply_client_update(root.wstring(), modified.wstring(), error), "an invalid payload cannot be installed");
	check(equal(proxy, package / L"version.dll"), "rejected payload leaves the installed DLL unchanged");
	for (const auto& entry : fs::recursive_directory_iterator(root))
		check(entry.path().filename().wstring().find(L".voice-update-") == std::wstring::npos, "transaction staging and backups are cleaned up");
	fs::remove_all(scratch);
	return failures ? 1 : 0;
}
