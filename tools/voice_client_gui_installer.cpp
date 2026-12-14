// UT4 Voice Client GUI Installer
// Installs the one-time voice account enrollment helper for the current user.
// This installer never asks for or handles the user's UT4 password.
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commctrl.h>
#include <sddl.h>
#include <userenv.h>
#include <tlhelp32.h>
#include <string>
#include <vector>
#include <fstream>
#include "client_update.h"

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "userenv.lib")

namespace {

// This project's own deployed ticket_service (Contabo VPS running
// ticket_service.exe behind Caddy's automatic HTTPS, using the free sslip.io
// wildcard-DNS service so a real certificate can be issued without owning a
// domain). Update this and rebuild if the ticket service ever moves to a
// different VPS/IP, same as RELAY_HOST in src\client_installer.cpp.
constexpr const wchar_t* kDefaultTicketHost = L"45-66-136-15.sslip.io";

constexpr int kAcceptCheck = 1002;
constexpr int kInstallButton = 1003;
constexpr int kCancelButton = 1004;
constexpr int kLaunchButton = 1005;
constexpr int kStatusLabel = 1006;
constexpr int kDisclaimerBox = 1007;
constexpr int kIconStatic = 1008;
constexpr UINT_PTR kLoginPollTimer = 1;

HWND g_accept_check = nullptr;
HWND g_install_button = nullptr;
HWND g_cancel_button = nullptr;
HWND g_launch_button = nullptr;
HWND g_status_label = nullptr;
HWND g_disclaimer_box = nullptr;
HFONT g_font = nullptr;
HFONT g_title_font = nullptr;
HICON g_ut4_icon = nullptr;
HANDLE g_interactive_user_token = nullptr;
HANDLE g_login_process = nullptr;
FILETIME g_login_started_at{};
std::wstring g_user_local_app_data;
std::wstring g_install_dir;
std::wstring g_login_path;
std::wstring g_game_path;

std::wstring module_directory() {
	wchar_t path[MAX_PATH]{};
	DWORD length = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
	if (length == 0 || length >= ARRAYSIZE(path)) return L".";
	std::wstring result(path, length);
	size_t slash = result.find_last_of(L"\\/");
	return slash == std::wstring::npos ? L"." : result.substr(0, slash);
}

std::wstring known_folder(REFKNOWNFOLDERID folder_id, HANDLE token) {
	PWSTR path = nullptr;
	if (FAILED(SHGetKnownFolderPath(folder_id, KF_FLAG_DEFAULT, token, &path))) return {};
	std::wstring result(path);
	CoTaskMemFree(path);
	return result;
}

bool initialize_interactive_user(std::wstring& error) {
	HWND shell = GetShellWindow();
	if (!shell) {
		error = L"Windows could not identify the signed-in desktop user.";
		return false;
	}
	DWORD process_id = 0;
	GetWindowThreadProcessId(shell, &process_id);
	HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id);
	if (!process) {
		error = L"Windows could not open the signed-in user's desktop process.";
		return false;
	}
	HANDLE token = nullptr;
	bool opened = OpenProcessToken(process, TOKEN_QUERY | TOKEN_DUPLICATE, &token) != FALSE;
	CloseHandle(process);
	if (!opened) {
		error = L"Windows could not read the signed-in user's security token.";
		return false;
	}
	DWORD access = TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY |
		TOKEN_ADJUST_DEFAULT | TOKEN_ADJUST_SESSIONID;
	bool duplicated = DuplicateTokenEx(token, access, nullptr, SecurityImpersonation,
		TokenPrimary, &g_interactive_user_token) != FALSE;
	CloseHandle(token);
	if (!duplicated) {
		error = L"Windows could not create a launch token for the signed-in user.";
		return false;
	}
	g_user_local_app_data = known_folder(FOLDERID_LocalAppData, g_interactive_user_token);
	if (g_user_local_app_data.empty()) {
		CloseHandle(g_interactive_user_token);
		g_interactive_user_token = nullptr;
		error = L"Windows could not locate the signed-in user's LocalAppData folder.";
		return false;
	}
	return true;
}

bool is_new_nonempty_file(const std::wstring& path) {
	WIN32_FILE_ATTRIBUTE_DATA attributes{};
	if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &attributes) ||
		CompareFileTime(&attributes.ftLastWriteTime, &g_login_started_at) < 0) {
		return false;
	}
	ULARGE_INTEGER size{};
	size.HighPart = attributes.nFileSizeHigh;
	size.LowPart = attributes.nFileSizeLow;
	return size.QuadPart > 0 && size.QuadPart <= 1024 * 1024;
}

bool account_credentials_verified() {
	const std::wstring ticket = g_user_local_app_data + L"\\UT4VoiceRelay\\relay-ticket.bin";
	return is_new_nonempty_file(ticket) && is_new_nonempty_file(ticket + L".transport-key");
}

bool ensure_directory(const std::wstring& path) {
	if (CreateDirectoryW(path.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS) return true;
	return false;
}

bool copy_file(const std::wstring& source, const std::wstring& destination) {
	return CopyFileW(source.c_str(), destination.c_str(), FALSE) != FALSE;
}

std::wstring current_user_sid() {
	DWORD bytes = 0;
	GetTokenInformation(g_interactive_user_token, TokenUser, nullptr, 0, &bytes);
	if (bytes == 0) return {};
	std::vector<BYTE> token_user(bytes);
	if (!GetTokenInformation(g_interactive_user_token, TokenUser, token_user.data(), bytes, &bytes)) return {};
	LPWSTR sid_text = nullptr;
	if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(token_user.data())->User.Sid, &sid_text)) return {};
	std::wstring sid(sid_text);
	LocalFree(sid_text);
	return sid;
}

bool read_user_environment(const wchar_t* name, std::wstring& value) {
	std::wstring sid = current_user_sid();
	if (sid.empty()) return false;
	std::wstring key_path = sid + L"\\Environment";
	HKEY key = nullptr;
	if (RegOpenKeyExW(HKEY_USERS, key_path.c_str(), 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return false;
	DWORD type = 0;
	DWORD bytes = 0;
	LONG query = RegQueryValueExW(key, name, nullptr, &type, nullptr, &bytes);
	RegCloseKey(key);
	if (query != ERROR_SUCCESS || type != REG_SZ || bytes == 0) return false;
	std::vector<wchar_t> buffer((bytes / sizeof(wchar_t)) + 1);
	key = nullptr;
	if (RegOpenKeyExW(HKEY_USERS, key_path.c_str(), 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return false;
	query = RegQueryValueExW(key, name, nullptr, &type,
		reinterpret_cast<LPBYTE>(buffer.data()), &bytes);
	RegCloseKey(key);
	if (query != ERROR_SUCCESS) return false;
	value.assign(buffer.data(), buffer.size());
	if (!value.empty() && value.back() == L'\0') value.pop_back();
	return true;
}

bool set_user_environment(const wchar_t* name, const std::wstring& value) {
	std::wstring sid = current_user_sid();
	if (sid.empty()) return false;
	std::wstring key_path = sid + L"\\Environment";
	HKEY key = nullptr;
	if (RegOpenKeyExW(HKEY_USERS, key_path.c_str(), 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) return false;
	LONG result = RegSetValueExW(key, name, 0, REG_SZ,
		reinterpret_cast<const BYTE*>(value.c_str()),
		static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
	RegCloseKey(key);
	if (result != ERROR_SUCCESS) return false;
	SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0,
		reinterpret_cast<LPARAM>(L"Environment"), SMTO_ABORTIFHUNG, 5000, nullptr);
	return true;
}

void set_status(const wchar_t* text) {
	SetWindowTextW(g_status_label, text);
}

void show_error(HWND owner, const wchar_t* text) {
	MessageBoxW(owner, text, L"UT4 Voice Client Installer", MB_OK | MB_ICONERROR);
}

void show_info(HWND owner, const wchar_t* text) {
	MessageBoxW(owner, text, L"UT4 Voice Client Installer", MB_OK | MB_ICONINFORMATION);
}

bool is_directory(const std::wstring& path) {
	DWORD attributes = GetFileAttributesW(path.c_str());
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool is_valid_ut4_root(const std::wstring& root) {
	return is_directory(root + L"\\Engine") && is_directory(root + L"\\UnrealTournament");
}

HICON find_ut4_icon() {
	std::vector<std::wstring> candidates;
	wchar_t program_files[MAX_PATH]{};
	if (SHGetFolderPathW(nullptr, CSIDL_PROGRAM_FILES, nullptr, SHGFP_TYPE_CURRENT, program_files) == S_OK) {
		candidates.emplace_back(std::wstring(program_files) + L"\\UnrealTournament\\Engine\\Binaries\\Win64\\UE4-Win64-Shipping.exe");
	}
	wchar_t local_app_data_path[MAX_PATH]{};
	if (SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, local_app_data_path) == S_OK) {
		candidates.emplace_back(std::wstring(local_app_data_path) + L"\\UnrealTournament\\Saved\\Config\\WindowsNoEditor\\Engine.ini");
	}
	for (const std::wstring& candidate : candidates) {
		if (candidate.size() > 5 && candidate.compare(candidate.size() - 4, 4, L".exe") == 0) {
			HICON large_icon = nullptr;
			HICON small_icon = nullptr;
			if (ExtractIconExW(candidate.c_str(), 0, &large_icon, &small_icon, 1) > 0) {
				if (small_icon) DestroyIcon(small_icon);
				if (large_icon) return large_icon;
			}
		}
	}
	return LoadIcon(nullptr, IDI_APPLICATION);
}

void create_shortcut(const std::wstring& shortcut_path, const std::wstring& target,
	const std::wstring& arguments, const std::wstring& description, const std::wstring& icon,
	int show_command = SW_SHOWNORMAL) {
	IShellLinkW* link = nullptr;
	IPersistFile* persist = nullptr;
	HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
		IID_IShellLinkW, reinterpret_cast<void**>(&link));
	if (SUCCEEDED(hr)) hr = link->SetPath(target.c_str());
	if (SUCCEEDED(hr) && !arguments.empty()) hr = link->SetArguments(arguments.c_str());
	if (SUCCEEDED(hr)) hr = link->SetDescription(description.c_str());
	if (SUCCEEDED(hr)) hr = link->SetIconLocation(icon.c_str(), 0);
	if (SUCCEEDED(hr)) hr = link->SetShowCmd(show_command);
	if (SUCCEEDED(hr)) hr = link->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&persist));
	if (SUCCEEDED(hr)) hr = persist->Save(shortcut_path.c_str(), TRUE);
	if (persist) persist->Release();
	if (link) link->Release();
}

bool write_voice_ini_patch_script(const std::wstring& path) {
	static const char script[] =
		"$ErrorActionPreference = 'Stop'\r\n"
		"$ini = Join-Path $env:USERPROFILE 'Documents\\UnrealTournament\\Saved\\Config\\WindowsNoEditor\\Engine.ini'\r\n"
		"if (-not (Test-Path -LiteralPath $ini)) { exit 0 }\r\n"
		"$content = [IO.File]::ReadAllText($ini)\r\n"
		"$onlinePattern = '(?ms)(^\\[OnlineSubsystem\\]\\r?\\n(?:(?!^\\[).)*?^bHasVoiceEnabled\\s*=)[^\\r\\n]*'\r\n"
		"$voicePattern = '(?ms)(^\\[Voice\\]\\r?\\n(?:(?!^\\[).)*?^bEnabled\\s*=)[^\\r\\n]*'\r\n"
		"if ([regex]::IsMatch($content, $onlinePattern)) { $content = [regex]::Replace($content, $onlinePattern, '${1}false', 1) } else { $content += \"`r`n[OnlineSubsystem]`r`nbHasVoiceEnabled=false`r`n\" }\r\n"
		"if ([regex]::IsMatch($content, $voicePattern)) { $content = [regex]::Replace($content, $voicePattern, '${1}false', 1) } else { $content += \"`r`n[Voice]`r`nbEnabled=false`r`n\" }\r\n"
		"[IO.File]::WriteAllText($ini, $content, [Text.UTF8Encoding]::new($false))\r\n";
	FILE* file = nullptr;
	if (_wfopen_s(&file, path.c_str(), L"wb") != 0 || !file) return false;
	bool written = fwrite(script, 1, sizeof(script) - 1, file) == sizeof(script) - 1;
	fclose(file);
	return written;
}

bool install_game_files(HWND window) {
	std::wstring root = known_folder(FOLDERID_ProgramFiles, g_interactive_user_token) + L"\\UnrealTournament";
	if (!is_valid_ut4_root(root)) {
		set_status(L"Choose the UT4 installation folder...");
		BROWSEINFOW browse{};
		browse.hwndOwner = window;
		browse.lpszTitle = L"Choose the UT4 folder that contains Engine and UnrealTournament";
		browse.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
		PIDLIST_ABSOLUTE folder = SHBrowseForFolderW(&browse);
		wchar_t path[MAX_PATH]{};
		bool selected = folder && SHGetPathFromIDListW(folder, path);
		if (folder) CoTaskMemFree(folder);
		if (!selected) {
			set_status(L"Installation cancelled: a UT4 folder is required.");
			show_error(window, L"You must choose the UT4 installation folder. No game files were changed.");
			return false;
		}
		root = path;
	}

	if (!is_valid_ut4_root(root)) {
		set_status(L"Installation cancelled: the selected folder is not a UT4 installation.");
		show_error(window, L"The selected folder is not valid. Choose the UT4 installation folder that directly contains both the Engine and UnrealTournament folders.");
		return false;
	}
	g_game_path = root + L"\\Engine\\Binaries\\Win64\\UE4-Win64-Shipping.exe";
	if (GetFileAttributesW(g_game_path.c_str()) == INVALID_FILE_ATTRIBUTES) {
		set_status(L"Installation cancelled: the UT4 executable is missing.");
		show_error(window, L"The selected folder does not contain the UT4 game executable.");
		return false;
	}

	set_status(L"Installing into the selected UT4 folder...");
	const std::wstring suffix = L"\\UnrealTournament\\Plugins\\NotForLicensees\\Vivox\\Binaries\\Win64\\vivoxsdk_x64.dll";
	for (const auto& file : std::vector<std::pair<std::wstring, std::wstring>>{
		{L"vivoxsdk_x64.dll", root + suffix},
		{L"version.dll", root + L"\\Engine\\Binaries\\Win64\\version.dll"}}) {
		const std::wstring source = module_directory() + L"\\" + file.first;
		const std::wstring backup = file.second + L".original";
		if (GetFileAttributesW(source.c_str()) == INVALID_FILE_ATTRIBUTES) {
			show_error(window, L"The package is missing a bundled voice DLL. Extract the complete updated ZIP."); return false;
		}
		if (GetFileAttributesW(file.second.c_str()) != INVALID_FILE_ATTRIBUTES &&
			GetFileAttributesW(backup.c_str()) == INVALID_FILE_ATTRIBUTES && !CopyFileW(file.second.c_str(), backup.c_str(), TRUE)) {
			show_error(window, L"Could not back up the game DLL. Close UT4 and run this installer as administrator using your own Windows account."); return false;
		}
		if (!CopyFileW(source.c_str(), file.second.c_str(), FALSE)) {
			show_error(window, L"Could not install the voice DLL. Verify the selected UT4 folder, close UT4, and run this installer as administrator using your own Windows account."); return false;
		}
	}
	return true;
}

bool apply_client_update(const std::wstring& root, const std::wstring& package, std::wstring& error) {
	client_update::Payload payload;
	if (!is_valid_ut4_root(root) || !client_update::verify_package(package, error, &payload)) {
		if (error.empty()) error = L"The update target is not a UT4 installation.";
		return false;
	}
	HANDLE processes = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (processes == INVALID_HANDLE_VALUE) { error = L"Could not check whether UT4 is running."; return false; }
	PROCESSENTRY32W entry{sizeof(entry)};
	bool running = false;
	bool enumerated = Process32FirstW(processes, &entry) != FALSE;
	if (enumerated) {
		do {
			if (_wcsicmp(entry.szExeFile, L"UE4-Win64-Shipping.exe") == 0) { running = true; break; }
		} while (Process32NextW(processes, &entry));
	}
	CloseHandle(processes);
	if (!enumerated || running) { error = L"Close UT4 before updating the voice client."; return false; }
	const std::wstring directory = g_user_local_app_data + L"\\UT4VoiceClient";
	if (!ensure_directory(directory)) { error = L"The installed client directory is unavailable."; return false; }
	std::vector<std::pair<std::wstring, std::wstring>> files{
		{L"version.dll", root + L"\\Engine\\Binaries\\Win64\\version.dll"},
		{L"vivoxsdk_x64.dll", root + L"\\UnrealTournament\\Plugins\\NotForLicensees\\Vivox\\Binaries\\Win64\\vivoxsdk_x64.dll"}};
	for (const auto& name : {L"voice_login.exe", L"Start-UT4Voice.ps1", L"client-release.json", L"client-release.p7s"})
		files.emplace_back(name, directory + L"\\" + name);
	const std::wstring suffix = L".voice-update-" + std::to_wstring(GetCurrentProcessId());
	std::vector<bool> existed;
	bool staged = true;
	for (const auto& file : files) {
		bool exists = GetFileAttributesW(file.second.c_str()) != INVALID_FILE_ATTRIBUTES;
		existed.push_back(exists);
		if (exists && !CopyFileW(file.second.c_str(), (file.second + suffix + L".bak").c_str(), TRUE)) {
			staged = false;
			break;
		}
		HANDLE output = CreateFileW((file.second + suffix).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (output == INVALID_HANDLE_VALUE) { staged = false; break; }
		const auto& bytes = payload.at(file.first);
		DWORD written = 0;
		bool saved = WriteFile(output, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) && written == bytes.size();
		CloseHandle(output);
		if (!saved) { staged = false; break; }
	}
	bool updated = staged;
	size_t applied = 0;
	if (staged) {
		for (const auto& file : files) {
			if (!MoveFileExW((file.second + suffix).c_str(), file.second.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
				updated = false;
				break;
			}
			++applied;
		}
	}
	bool restored = true;
	if (!updated) {
		while (applied > 0) {
			--applied;
			const auto& destination = files[applied].second;
			bool ok = existed[applied] ? MoveFileExW((destination + suffix + L".bak").c_str(),
				destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE : DeleteFileW(destination.c_str()) != FALSE;
			if (!ok) restored = false;
		}
		error = restored ? L"The update could not be installed. Close UT4 and retry; the previous installation was preserved." :
			L"The update failed and could not be fully rolled back. Backup files remain beside the client files. Reinstall the client before playing.";
	}
	for (const auto& file : files) {
		DeleteFileW((file.second + suffix).c_str());
		if (restored) DeleteFileW((file.second + suffix + L".bak").c_str());
	}
	return updated;
}

void install(HWND window) {
	if (SendMessageW(g_accept_check, BM_GETCHECK, 0, 0) != BST_CHECKED) {
		show_error(window, L"Please read and agree to the disclaimer before installing.");
		return;
	}
	std::wstring ticket_host = kDefaultTicketHost;
	std::wstring ticket_port = L"443";
	std::wstring relay_host = L"45.66.136.15";
	std::wstring relay_port = L"52020";
	std::wstring existing_ticket_host;
	std::wstring existing_ticket_port;
	std::wstring existing_relay_host;
	std::wstring existing_relay_port;
	if (read_user_environment(L"VIVOX_TICKET_HOST", existing_ticket_host) && !existing_ticket_host.empty()) ticket_host = existing_ticket_host;
	if (read_user_environment(L"VIVOX_TICKET_PORT", existing_ticket_port) && !existing_ticket_port.empty()) ticket_port = existing_ticket_port;
	if (read_user_environment(L"VIVOX_RELAY_HOST", existing_relay_host) && !existing_relay_host.empty()) relay_host = existing_relay_host;
	if (read_user_environment(L"VIVOX_RELAY_PORT", existing_relay_port) && !existing_relay_port.empty()) relay_port = existing_relay_port;

	std::wstring source = module_directory() + L"\\voice_login.exe";
	if (GetFileAttributesW(source.c_str()) == INVALID_FILE_ATTRIBUTES) {
		show_error(window, L"voice_login.exe is missing next to this installer. Extract the complete installer package and try again.");
		return;
	}
	std::wstring package_error;
	if (!client_update::verify_package(module_directory(), package_error)) {
		show_error(window, package_error.c_str());
		return;
	}
	if (!install_game_files(window)) return;
	g_install_dir = g_user_local_app_data + L"\\UT4VoiceClient";
	g_login_path = g_install_dir + L"\\voice_login.exe";
	set_status(L"Installing for this Windows user...");
	EnableWindow(g_install_button, FALSE);

	if (!ensure_directory(g_install_dir) || !copy_file(source, g_login_path)) {
		EnableWindow(g_install_button, TRUE);
		show_error(window, L"Could not install voice_login.exe. Check that your security software is not blocking the package and try again.");
		set_status(L"Installation failed.");
		return;
	}
	for (const auto& name : {L"Start-UT4Voice.ps1", L"client-release.json", L"client-release.p7s"}) {
		if (!copy_file(module_directory() + L"\\" + name, g_install_dir + L"\\" + name)) {
			show_error(window, L"Could not install the automatic updater. Installation is incomplete.");
			return;
		}
	}
	if (!write_voice_ini_patch_script(g_install_dir + L"\\Ensure-Voice-Ini.ps1")) {
		EnableWindow(g_install_button, TRUE);
		show_error(window, L"Could not install the UT4 voice configuration update script.");
		set_status(L"Installation incomplete.");
		return;
	}
	if (!set_user_environment(L"VIVOX_TICKET_HOST", ticket_host) ||
		!set_user_environment(L"VIVOX_TICKET_PORT", ticket_port) ||
		!set_user_environment(L"VIVOX_RELAY_HOST", relay_host) ||
		!set_user_environment(L"VIVOX_RELAY_PORT", relay_port)) {
		EnableWindow(g_install_button, TRUE);
		show_error(window, L"The helper was copied, but Windows would not save the automatic voice service settings for your user.");
		set_status(L"Installation incomplete.");
		return;
	}
	std::wstring desktop = known_folder(FOLDERID_Desktop, g_interactive_user_token);
	if (!desktop.empty()) {
		create_shortcut(desktop + L"\\UT4 Voice Account Setup.lnk", g_login_path, L"",
			L"Set up UT4 automatic voice chat authentication", g_login_path);
		create_shortcut(desktop + L"\\UT4 Voice Client.lnk", g_login_path,
			L"--launch-game \"" + g_game_path + L"\"", L"Start UT4 with voice chat",
			g_game_path, SW_HIDE);
	}

	set_status(L"Installation complete. You can now set up your UT4 account.");
	EnableWindow(g_launch_button, TRUE);
	EnableWindow(g_install_button, FALSE);
	show_info(window, L"UT4 Voice Client was installed for this Windows user.\n\nClick 'Set Up Account' and enter your UT4 username and password in the masked setup window. The installer does not see or store your password.");
}

void launch_account_setup(HWND window) {
	if (g_login_process) return;
	if (g_login_path.empty() || GetFileAttributesW(g_login_path.c_str()) == INVALID_FILE_ATTRIBUTES) {
		show_error(window, L"Install the voice client before starting account setup.");
		return;
	}
	std::wstring command_line = L"\"" + g_login_path + L"\"";
	std::vector<wchar_t> mutable_command(command_line.begin(), command_line.end());
	mutable_command.push_back(L'\0');
	STARTUPINFOW startup{sizeof(startup)};
	PROCESS_INFORMATION process{};
	LPVOID environment = nullptr;
	if (!CreateEnvironmentBlock(&environment, g_interactive_user_token, FALSE)) {
		show_error(window, L"Windows could not create the signed-in user's account-setup environment.");
		return;
	}
	GetSystemTimeAsFileTime(&g_login_started_at);
	BOOL launched = CreateProcessWithTokenW(g_interactive_user_token, LOGON_WITH_PROFILE,
		g_login_path.c_str(), mutable_command.data(), CREATE_NEW_CONSOLE | CREATE_UNICODE_ENVIRONMENT,
		environment, g_install_dir.c_str(), &startup, &process);
	DestroyEnvironmentBlock(environment);
	if (!launched) {
		show_error(window, L"Windows could not start voice_login.exe as the signed-in desktop user.");
		return;
	}
	CloseHandle(process.hThread);
	g_login_process = process.hProcess;
	EnableWindow(g_launch_button, FALSE);
	set_status(L"Account setup is running. Complete the login window...");
	SetTimer(window, kLoginPollTimer, 250, nullptr);
}

void poll_account_setup(HWND window) {
	if (!g_login_process) return;
	DWORD exit_code = STILL_ACTIVE;
	if (!GetExitCodeProcess(g_login_process, &exit_code) || exit_code == STILL_ACTIVE) return;
	KillTimer(window, kLoginPollTimer);
	CloseHandle(g_login_process);
	g_login_process = nullptr;
	EnableWindow(g_launch_button, TRUE);
	if (exit_code != 0) {
		set_status(L"Account setup failed. Correct the error shown in the login window and try again.");
		show_error(window, L"The UT4 account was not added. Account setup reported an error. Review the login window, then click 'Set Up Account' to retry.");
		return;
	}
	if (!account_credentials_verified()) {
		set_status(L"Account setup could not be verified.");
		show_error(window, L"Account setup returned success, but the new encrypted ticket and relay credential could not be verified for this Windows user. The account was not marked as added.");
		return;
	}
	set_status(L"Account added and credentials verified successfully.");
	show_info(window, L"UT4 account setup succeeded. The signed ticket, relay credential, and one-time game login were saved with Windows encryption for this user. Use the 'UT4 Voice Client' desktop shortcut to start the game and sign in automatically.");
	DestroyWindow(window);
}

HWND add_control(const wchar_t* class_name, const wchar_t* text, DWORD style, int x, int y, int width, int height, HWND parent, int id) {
	HWND control = CreateWindowExW(0, class_name, text, style, x, y, width, height, parent,
		reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
	if (control && g_font) SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(g_font), TRUE);
	return control;
}

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
	switch (message) {
	case WM_CREATE: {
		g_font = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
			OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
		g_title_font = CreateFontW(-28, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
			OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
		g_ut4_icon = find_ut4_icon();
		CreateWindowExW(0, L"STATIC", nullptr, WS_CHILD | WS_VISIBLE | SS_ICON,
			20, 18, 64, 64, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIconStatic)), GetModuleHandleW(nullptr), nullptr);
		HWND icon_control = GetDlgItem(window, kIconStatic);
		if (icon_control) SendMessageW(icon_control, STM_SETICON, reinterpret_cast<WPARAM>(g_ut4_icon), 0);
		HWND title = add_control(L"STATIC", L"UT4 Voice Client", WS_CHILD | WS_VISIBLE,
			100, 22, 400, 40, window, 0);
		SendMessageW(title, WM_SETFONT, reinterpret_cast<WPARAM>(g_title_font), TRUE);
		add_control(L"STATIC", L"Automatic voice chat account setup", WS_CHILD | WS_VISIBLE,
			103, 62, 400, 24, window, 0);
		add_control(L"STATIC", L"Disclaimer and important information", WS_CHILD | WS_VISIBLE,
			24, 100, 480, 24, window, 0);
		g_disclaimer_box = add_control(L"EDIT",
			L"This is unofficial community software and is not affiliated with or endorsed by Epic Games, Unreal Tournament, or Vivox.\r\n\r\n"
			L"The installer configures the automatic voice-chat helper for this Windows user, connecting it to this project's own ticket service. You are responsible for confirming that you trust this software and its operator before installing it. Installation replaces the game's Vivox SDK dependency and installs the mic-overlay DLL, preserving existing files as .original backups. Successful HTTPS account enrollment also provisions a transport credential and signed account ticket, protected on disk for this Windows user by DPAPI.\r\n\r\n"
			L"The installer does not collect your UT4 password. When you choose account setup, voice_login.exe sends your login to the UT4 master service and sends a one-time exchange code to the ticket service so it can issue your voice ticket. The password is masked, kept in memory only, and is not written by this installer.\r\n\r\n"
			L"Voice chat may transmit audio and account identifiers over the configured relay. Do not use this software if you do not agree to that arrangement. Review the project source and service operator's policies before proceeding.",
			WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL,
			24, 128, 480, 198, window, kDisclaimerBox);
		SendMessageW(g_disclaimer_box, EM_SETSEL, 0, 0);
		g_accept_check = add_control(L"BUTTON", L"I have read and agree to the disclaimer above.", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
			24, 336, 480, 28, window, kAcceptCheck);
		g_install_button = add_control(L"BUTTON", L"Install", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
			270, 380, 110, 34, window, kInstallButton);
		g_launch_button = add_control(L"BUTTON", L"Set Up Account", WS_CHILD | WS_VISIBLE | WS_DISABLED,
			390, 380, 114, 34, window, kLaunchButton);
		g_cancel_button = add_control(L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE,
			150, 380, 100, 34, window, kCancelButton);
		g_status_label = add_control(L"STATIC", L"Accept the disclaimer and click Install.", WS_CHILD | WS_VISIBLE,
			24, 424, 480, 28, window, kStatusLabel);
		return 0;
	}
	case WM_COMMAND:
		switch (LOWORD(wparam)) {
		case kInstallButton: install(window); return 0;
		case kLaunchButton: launch_account_setup(window); return 0;
		case kCancelButton: DestroyWindow(window); return 0;
		default: break;
		}
		break;
	case WM_TIMER:
		if (wparam == kLoginPollTimer) poll_account_setup(window);
		return 0;
	case WM_CLOSE: DestroyWindow(window); return 0;
	case WM_DESTROY:
		KillTimer(window, kLoginPollTimer);
		if (g_login_process) CloseHandle(g_login_process);
		if (g_interactive_user_token) CloseHandle(g_interactive_user_token);
		if (g_ut4_icon) DestroyIcon(g_ut4_icon);
		if (g_font) DeleteObject(g_font);
		if (g_title_font) DeleteObject(g_title_font);
		PostQuitMessage(0);
		return 0;
	default: break;
	}
	return DefWindowProcW(window, message, wparam, lparam);
}

bool is_running_as_administrator() {
	SID_IDENTIFIER_AUTHORITY authority = SECURITY_NT_AUTHORITY;
	PSID administrators = nullptr;
	if (!AllocateAndInitializeSid(&authority, 2, SECURITY_BUILTIN_DOMAIN_RID,
		DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &administrators)) {
		return false;
	}
	BOOL is_member = FALSE;
	BOOL checked = CheckTokenMembership(nullptr, administrators, &is_member);
	FreeSid(administrators);
	return checked && is_member;
}

bool relaunch_as_administrator() {
	wchar_t executable[MAX_PATH]{};
	DWORD length = GetModuleFileNameW(nullptr, executable, ARRAYSIZE(executable));
	if (length == 0 || length >= ARRAYSIZE(executable)) return false;
	SHELLEXECUTEINFOW launch{sizeof(launch)};
	launch.lpVerb = L"runas";
	launch.lpFile = executable;
	launch.nShow = SW_SHOWNORMAL;
	return ShellExecuteExW(&launch) != FALSE;
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show_command) {
	if (!is_running_as_administrator()) {
		if (!relaunch_as_administrator()) {
			MessageBoxW(nullptr, L"Administrator permission is required to install files into the UT4 folder.",
				L"UT4 Voice Client Installer", MB_OK | MB_ICONERROR);
			return 1;
		}
		return 0;
	}

	INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES};
	InitCommonControlsEx(&controls);
	CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	std::wstring user_error;
	if (!initialize_interactive_user(user_error)) {
		MessageBoxW(nullptr, user_error.c_str(), L"UT4 Voice Client Installer", MB_OK | MB_ICONERROR);
		CoUninitialize();
		return 1;
	}

	int argument_count = 0;
	LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &argument_count);
	if (arguments && argument_count == 3 && std::wstring(arguments[1]) == L"--update") {
		std::wstring error;
		bool updated = apply_client_update(arguments[2], module_directory(), error);
		LocalFree(arguments);
		if (!updated) show_error(nullptr, error.c_str());
		CloseHandle(g_interactive_user_token);
		CoUninitialize();
		return updated ? 0 : 1;
	}
	if (arguments) LocalFree(arguments);

	WNDCLASSW window_class{};
	window_class.lpfnWndProc = window_proc;
	window_class.hInstance = instance;
	window_class.hCursor = LoadCursor(nullptr, IDC_ARROW);
	window_class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
	window_class.lpszClassName = L"UT4VoiceClientGuiInstaller";
	RegisterClassW(&window_class);

	HWND window = CreateWindowExW(WS_EX_APPWINDOW, window_class.lpszClassName,
		L"UT4 Voice Client Installer", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
		CW_USEDEFAULT, CW_USEDEFAULT, 550, 505, nullptr, nullptr, instance, nullptr);
	if (!window) {
		CloseHandle(g_interactive_user_token);
		g_interactive_user_token = nullptr;
		CoUninitialize();
		return 1;
	}
	ShowWindow(window, show_command);
	UpdateWindow(window);

	MSG message{};
	while (GetMessageW(&message, nullptr, 0, 0) > 0) {
		TranslateMessage(&message);
		DispatchMessageW(&message);
	}
	CoUninitialize();
	return static_cast<int>(message.wParam);
}
