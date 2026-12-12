// UT4 Voice Client GUI Installer
// Installs the one-time voice account enrollment helper for the current user.
// This installer never asks for or handles the user's UT4 password.
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commctrl.h>
#include <string>
#include <vector>
#include <fstream>

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "advapi32.lib")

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

HWND g_accept_check = nullptr;
HWND g_install_button = nullptr;
HWND g_cancel_button = nullptr;
HWND g_launch_button = nullptr;
HWND g_status_label = nullptr;
HWND g_disclaimer_box = nullptr;
HFONT g_font = nullptr;
HFONT g_title_font = nullptr;
HICON g_ut4_icon = nullptr;
std::wstring g_install_dir;
std::wstring g_login_path;

std::wstring module_directory() {
	wchar_t path[MAX_PATH]{};
	DWORD length = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
	if (length == 0 || length >= ARRAYSIZE(path)) return L".";
	std::wstring result(path, length);
	size_t slash = result.find_last_of(L"\\/");
	return slash == std::wstring::npos ? L"." : result.substr(0, slash);
}

std::wstring local_app_data() {
	wchar_t path[MAX_PATH]{};
	if (SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, path) != S_OK) {
		return {};
	}
	return path;
}

std::wstring desktop_directory() {
	wchar_t path[MAX_PATH]{};
	if (SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, SHGFP_TYPE_CURRENT, path) != S_OK) {
		return {};
	}
	return path;
}

bool ensure_directory(const std::wstring& path) {
	if (CreateDirectoryW(path.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS) return true;
	return false;
}

bool copy_file(const std::wstring& source, const std::wstring& destination) {
	return CopyFileW(source.c_str(), destination.c_str(), FALSE) != FALSE;
}

bool set_user_environment(const wchar_t* name, const std::wstring& value) {
	HKEY key = nullptr;
	if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Environment", 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) {
		return false;
	}
	LONG result = RegSetValueExW(key, name, 0, REG_SZ,
		reinterpret_cast<const BYTE*>(value.c_str()),
		static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
	RegCloseKey(key);
	if (result != ERROR_SUCCESS) return false;
	SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0,
		reinterpret_cast<LPARAM>(L"Environment"), SMTO_ABORTIFHUNG, 5000, nullptr);
	SetEnvironmentVariableW(name, value.c_str());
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
	return LoadIconW(nullptr, IDI_APPLICATION);
}

void create_shortcut(const std::wstring& shortcut_path, const std::wstring& target) {
	IShellLinkW* link = nullptr;
	IPersistFile* persist = nullptr;
	HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
		IID_IShellLinkW, reinterpret_cast<void**>(&link));
	if (SUCCEEDED(hr)) hr = link->SetPath(target.c_str());
	if (SUCCEEDED(hr)) hr = link->SetDescription(L"Set up UT4 automatic voice chat authentication");
	if (SUCCEEDED(hr)) hr = link->SetIconLocation(target.c_str(), 0);
	if (SUCCEEDED(hr)) hr = link->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&persist));
	if (SUCCEEDED(hr)) hr = persist->Save(shortcut_path.c_str(), TRUE);
	if (persist) persist->Release();
	if (link) link->Release();
}

bool install_game_files(HWND window) {
	wchar_t program_files[MAX_PATH]{};
	if (SHGetFolderPathW(nullptr, CSIDL_PROGRAM_FILES, nullptr, SHGFP_TYPE_CURRENT, program_files) != S_OK) {
		show_error(window, L"Could not locate Program Files.");
		return false;
	}
	const std::wstring suffix = L"\\UnrealTournament\\Plugins\\NotForLicensees\\Vivox\\Binaries\\Win64\\vivoxsdk_x64.dll";
	std::wstring root = std::wstring(program_files) + L"\\UnrealTournament";
	if (GetFileAttributesW((root + suffix).c_str()) == INVALID_FILE_ATTRIBUTES) {
		BROWSEINFOW browse{};
		browse.hwndOwner = window;
		browse.lpszTitle = L"Select the UT4 install folder containing Engine and UnrealTournament";
		browse.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
		PIDLIST_ABSOLUTE folder = SHBrowseForFolderW(&browse);
		wchar_t path[MAX_PATH]{};
		bool selected = folder && SHGetPathFromIDListW(folder, path);
		CoTaskMemFree(folder);
		if (!selected) { show_error(window, L"A UT4 install folder is required. Installation cancelled."); return false; }
		root = path;
	}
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

void install(HWND window) {
	if (SendMessageW(g_accept_check, BM_GETCHECK, 0, 0) != BST_CHECKED) {
		show_error(window, L"Please read and agree to the disclaimer before installing.");
		return;
	}
	std::wstring host = kDefaultTicketHost;

	std::wstring source = module_directory() + L"\\voice_login.exe";
	if (GetFileAttributesW(source.c_str()) == INVALID_FILE_ATTRIBUTES) {
		show_error(window, L"voice_login.exe is missing next to this installer. Extract the complete installer package and try again.");
		return;
	}
	std::wstring app_data = local_app_data();
	if (app_data.empty()) {
		show_error(window, L"Windows could not locate your LocalAppData folder.");
		return;
	}
	if (!install_game_files(window)) return;
	g_install_dir = app_data + L"\\UT4VoiceClient";
	g_login_path = g_install_dir + L"\\voice_login.exe";
	set_status(L"Installing for this Windows user...");
	EnableWindow(g_install_button, FALSE);

	if (!ensure_directory(g_install_dir) || !copy_file(source, g_login_path)) {
		EnableWindow(g_install_button, TRUE);
		show_error(window, L"Could not install voice_login.exe. Check that your security software is not blocking the package and try again.");
		set_status(L"Installation failed.");
		return;
	}
	if (!set_user_environment(L"VIVOX_TICKET_HOST", host) ||
		!set_user_environment(L"VIVOX_TICKET_PORT", L"443") ||
		!set_user_environment(L"VIVOX_RELAY_HOST", L"45.66.136.15") ||
		!set_user_environment(L"VIVOX_RELAY_PORT", L"52020")) {
		EnableWindow(g_install_button, TRUE);
		show_error(window, L"The helper was copied, but Windows would not save the automatic voice service settings for your user.");
		set_status(L"Installation incomplete.");
		return;
	}
	std::wstring desktop = desktop_directory();
	if (!desktop.empty()) create_shortcut(desktop + L"\\UT4 Voice Account Setup.lnk", g_login_path);

	set_status(L"Installation complete. You can now set up your UT4 account.");
	EnableWindow(g_launch_button, TRUE);
	EnableWindow(g_install_button, FALSE);
	show_info(window, L"UT4 Voice Client was installed for this Windows user.\n\nClick 'Set Up Account' and enter your UT4 username and password in the masked setup window. The installer does not see or store your password.");
}

void launch_account_setup(HWND window) {
	if (g_login_path.empty() || GetFileAttributesW(g_login_path.c_str()) == INVALID_FILE_ATTRIBUTES) {
		show_error(window, L"Install the voice client before starting account setup.");
		return;
	}
	HINSTANCE result = ShellExecuteW(window, L"open", g_login_path.c_str(), nullptr, g_install_dir.c_str(), SW_SHOWNORMAL);
	if (reinterpret_cast<INT_PTR>(result) <= 32) {
		show_error(window, L"Windows could not start voice_login.exe.");
	}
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
	case WM_CLOSE: DestroyWindow(window); return 0;
	case WM_DESTROY:
		if (g_ut4_icon) DestroyIcon(g_ut4_icon);
		if (g_font) DeleteObject(g_font);
		if (g_title_font) DeleteObject(g_title_font);
		PostQuitMessage(0);
		return 0;
	default: break;
	}
	return DefWindowProcW(window, message, wparam, lparam);
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show_command) {
	INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES};
	InitCommonControlsEx(&controls);
	CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

	WNDCLASSW window_class{};
	window_class.lpfnWndProc = window_proc;
	window_class.hInstance = instance;
	window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	window_class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
	window_class.lpszClassName = L"UT4VoiceClientGuiInstaller";
	RegisterClassW(&window_class);

	HWND window = CreateWindowExW(WS_EX_APPWINDOW, window_class.lpszClassName,
		L"UT4 Voice Client Installer", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
		CW_USEDEFAULT, CW_USEDEFAULT, 550, 505, nullptr, nullptr, instance, nullptr);
	if (!window) return 1;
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
