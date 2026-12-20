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
void write_text(const fs::path& path, const char* text) {
	fs::create_directories(path.parent_path());
	std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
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
	const fs::path desktop = scratch / L"Desktop";
	const fs::path redirected = scratch / L"RedirectedDesktop";
	const std::vector<std::wstring> fixture_desktops{desktop.wstring(), redirected.wstring(), (scratch / L"Missing" / L"Desktop").wstring()};
	for (const auto& dir : {desktop, redirected}) {
		for (const wchar_t* name : {L"UT4 Voice Host.lnk", L"Unreal Tournament 4 with Voice.lnk",
			L"UT4 Voice Client.lnk", L"UT4 Voice Account Setup.lnk", L"UT4 Friends.lnk", L"UT4 Voice Friends.lnk", L"UT4 Voice Client Uninstaller.lnk"})
			write_old(dir / name);
		write_old(dir / L"UT4 Community Convergence Launcher.lnk");
		write_old(dir / L"Unrelated.lnk");
	}
	check(remove_legacy_client_shortcuts(fixture_desktops, error), "legacy shortcut cleanup succeeds across desktop folders, including missing folders");
	for (const auto& dir : {desktop, redirected}) {
		for (const wchar_t* name : {L"UT4 Voice Host.lnk", L"Unreal Tournament 4 with Voice.lnk",
			L"UT4 Voice Client.lnk", L"UT4 Voice Account Setup.lnk", L"UT4 Friends.lnk", L"UT4 Voice Friends.lnk", L"UT4 Voice Client Uninstaller.lnk"})
			check(!fs::exists(dir / name), "each legacy desktop shortcut is removed");
		check(is_old(dir / L"UT4 Community Convergence Launcher.lnk") && is_old(dir / L"Unrelated.lnk"),
			"new and unrelated shortcuts are preserved");
	}
	const fs::path locked_shortcut = desktop / L"UT4 Voice Client.lnk";
	write_old(locked_shortcut);
	HANDLE shortcut_lock = CreateFileW(locked_shortcut.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
	check(shortcut_lock != INVALID_HANDLE_VALUE, "lock a disposable old shortcut");
	error.clear();
	check(!remove_legacy_client_shortcuts(fixture_desktops, error) && error.find(locked_shortcut.wstring()) != std::wstring::npos,
		"locked old shortcut is reported with its path");
	if (shortcut_lock != INVALID_HANDLE_VALUE) CloseHandle(shortcut_lock);
	error.clear();
	check(remove_legacy_client_shortcuts(fixture_desktops, error) && !fs::exists(locked_shortcut), "retry removes the unlocked old shortcut");
	const fs::path root = scratch / L"Game";
	g_user_local_app_data = (scratch / L"User").wstring();
	const fs::path client = fs::path(g_user_local_app_data) / L"UT4VoiceClient";
	const fs::path proxy = root / L"Engine\\Binaries\\Win64\\version.dll";
	const fs::path sdk = root / L"UnrealTournament\\Plugins\\NotForLicensees\\Vivox\\Binaries\\Win64\\vivoxsdk_x64.dll";
	std::vector<fs::path> targets{proxy, sdk, client / L"version.dll", client / L"vivoxsdk_x64.dll"};
	for (const auto& name : {L"voice_login.exe", L"UT4VoiceClient-Uninstaller.exe", L"Start-UT4Voice.ps1", L"client-release.json", L"client-release.p7s"})
		targets.push_back(client / name);
	for (const auto& path : targets) write_old(path);
	const fs::path username = client / L"username.bin";
	const fs::path credential = client / L"password.bin";
	write_old(credential);
	check(!has_saved_voice_account(), "a partial saved account triggers account setup");
	write_old(username);
	check(has_saved_voice_account(), "nonempty username and password are recognized as a saved account");
	write_text(username, "");
	check(!has_saved_voice_account(), "an empty credential file triggers account setup");
	write_old(username);

	HANDLE locked = CreateFileW(sdk.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
	check(locked != INVALID_HANDLE_VALUE, "lock a disposable game DLL to simulate a running game");
	check(!apply_client_update(root.wstring(), package.wstring(), error, false), "locked game DLL rejects the update");
	if (locked != INVALID_HANDLE_VALUE) CloseHandle(locked);
	for (const auto& path : targets) check(is_old(path), "failed update rolls back all previously replaced files");
	check(is_old(credential), "failed update preserves account credentials");

	error.clear();
	check(apply_client_update(root.wstring(), package.wstring(), error, false), "update succeeds after the disposable DLL is unlocked");
	for (const auto& path : targets) check(equal(path, package / path.filename()), "installed file exactly matches its signed payload");
	check(equal(client / L"UT4VoiceClient-Uninstaller.exe", package / L"UT4VoiceClient-GUI-Installer.exe"),
		"the compatible update payload installs its verified installer bytes as the uninstaller");
	check(is_old(credential), "successful update preserves account credentials");

	const fs::path modified = scratch / L"ModifiedPackage";
	fs::create_directory(modified);
	for (const auto& entry : fs::directory_iterator(package)) {
		if (entry.is_regular_file()) fs::copy_file(entry.path(), modified / entry.path().filename());
	}
	std::ofstream(modified / L"voice_login.exe", std::ios::binary | std::ios::app) << "tampered";
	error.clear();
	check(!client_update::verify_package(modified.wstring(), error), "modified executable is rejected before elevated installation");
	check(!apply_client_update(root.wstring(), modified.wstring(), error, false), "an invalid payload cannot be installed");
	check(equal(proxy, package / L"version.dll"), "rejected payload leaves the installed DLL unchanged");
	for (const auto& entry : fs::recursive_directory_iterator(root))
		check(entry.path().filename().wstring().find(L".voice-update-") == std::wstring::npos, "transaction staging and backups are cleaned up");

	const fs::path recovery_root = scratch / L"RecoveryTest";
	const fs::path recovery_live = recovery_root / L"game.dll";
	const fs::path recovery_backup = recovery_root / L"game.dll.original";
	const fs::path recovery_durable = recovery_root / L"FactoryBackup" / L"game.dll";
	const fs::path recovery_replacement = recovery_root / L"package.dll";
	write_text(recovery_live, "voice-client-file");
	write_text(recovery_replacement, "voice-client-file");
	write_text(recovery_durable, "factory-file");
	error.clear();
	check(save_original_state(recovery_live.wstring(), recovery_backup.wstring(), recovery_durable.wstring(), recovery_replacement.wstring(), error),
		"deleted adjacent backup is restored from durable recovery storage");
	check(equal(recovery_backup, recovery_durable), "restored adjacent backup exactly matches durable recovery storage");
	write_text(recovery_backup, "voice-client-file");
	error.clear();
	check(save_original_state(recovery_live.wstring(), recovery_backup.wstring(), recovery_durable.wstring(), recovery_replacement.wstring(), error),
		"replacement bytes cannot poison the adjacent backup");
	check(equal(recovery_backup, recovery_durable), "poisoned adjacent backup is repaired with original bytes");
	write_text(recovery_durable, "voice-client-file");
	write_text(recovery_backup, "factory-file");
	error.clear();
	check(save_original_state(recovery_live.wstring(), recovery_backup.wstring(), recovery_durable.wstring(), recovery_replacement.wstring(), error),
		"replacement bytes cannot poison durable recovery storage");
	check(equal(recovery_backup, recovery_durable), "durable recovery storage is rebuilt from the adjacent original");
	write_text(recovery_durable, "voice-client-file");
	write_text(recovery_backup, "voice-client-file");
	error.clear();
	check(!save_original_state(recovery_live.wstring(), recovery_backup.wstring(), recovery_durable.wstring(), recovery_replacement.wstring(), error),
		"recovery refuses replacement bytes in live, adjacent, and durable locations");

	fs::remove(client / L"client-release.json");
	write_text(recovery_live, "fresh-reinstall-file");
	fs::remove(recovery_backup);
	error.clear();
	check(save_original_state(recovery_live.wstring(), recovery_backup.wstring(), recovery_durable.wstring(), recovery_replacement.wstring(), error),
		"a clean game reinstall refreshes obsolete durable recovery state");
	check(equal(recovery_live, recovery_durable) && equal(recovery_live, recovery_backup),
		"refreshed recovery state exactly matches the reinstalled game file");
	fs::remove(recovery_live);
	fs::remove(recovery_backup);
	error.clear();
	check(save_original_state(recovery_live.wstring(), recovery_backup.wstring(), recovery_durable.wstring(), recovery_replacement.wstring(), error),
		"a clean reinstall records that an original DLL was absent");
	check(fs::exists(recovery_durable.wstring() + L".absent") && fs::exists(recovery_backup.wstring() + L".absent"),
		"absent original state is durable and adjacent to the game target");

	write_old(client / L"client-release.json");
	const fs::path legacy_root = scratch / L"LegacyAbsent";
	const fs::path legacy_live = legacy_root / L"version.dll";
	const fs::path legacy_backup = legacy_root / L"version.dll.original";
	const fs::path legacy_recovery = legacy_root / L"FactoryBackup\\version.dll";
	const fs::path legacy_replacement = legacy_root / L"package\\version.dll";
	fs::create_directories(legacy_recovery.parent_path());
	write_text(legacy_live, "voice-client-file");
	write_text(legacy_replacement, "voice-client-file");
	error.clear();
	check(save_original_state(legacy_live.wstring(), legacy_backup.wstring(), legacy_recovery.wstring(), legacy_replacement.wstring(), error),
		"legacy installs migrate an originally absent version.dll without an old marker");
	check(fs::exists(legacy_backup.wstring() + L".absent") && fs::exists(legacy_recovery.wstring() + L".absent"),
		"legacy absent version.dll migration creates adjacent and durable markers");

	std::wstring saved_root;
	error.clear();
	check(write_game_root(L"D:\\Games\\CustomUT4", error) && read_game_root(saved_root) && saved_root == L"D:\\Games\\CustomUT4",
		"the uninstaller preserves the exact custom UT4 installation path");
	check(factory_backup_directory(L"C:\\Games\\UT4") != factory_backup_directory(L"D:\\UT4"),
		"different custom game paths use isolated durable recovery directories");
	fs::remove_all(scratch);
	return failures ? 1 : 0;
}
