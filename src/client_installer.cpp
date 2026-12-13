// Standalone client installer: installs the stub Vivox SDK and configures
// this PC to connect to a fixed, pre-configured relay (our VPS). No
// host/client prompt, no relay_server.exe required - this is strictly the
// "someone else is hosting" path, fully automated except for the relay key.
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <direct.h>

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")

// The relay's fixed public address. Only the key changes between installs.
#define RELAY_HOST "45.66.136.15"
#define RELAY_PORT "52020"
#define INSTALLER_BUILD "Vivox-Repair-v31-IdBasedMute-20261211"

void log_msg(const char* fmt, ...) {
	va_list args;
	va_start(args, fmt);
	char buf[512];
	vsnprintf_s(buf, sizeof(buf), sizeof(buf) - 1, fmt, args);
	va_end(args);
	printf("%s\n", buf);
}

void pause_for_enter(const char* title) {
	if (title != NULL) {
		printf("\n%s\n", title);
	}
	printf("Press Enter to exit...\n");
	int ch;
	while ((ch = getchar()) != '\n' && ch != EOF) {
	}
	getchar();
}

BOOL copy_file(const char* source, const char* dest) {
	if (CopyFileA(source, dest, FALSE)) {
		log_msg("[OK] Copied %s", dest);
		return TRUE;
	}
	log_msg("[ERROR] Failed to copy %s to %s (error %lu)", source, dest, GetLastError());
	return FALSE;
}

BOOL files_equal(const char* first_path, const char* second_path) {
	FILE* first = NULL;
	FILE* second = NULL;
	if (fopen_s(&first, first_path, "rb") != 0 || first == NULL) return FALSE;
	if (fopen_s(&second, second_path, "rb") != 0 || second == NULL) {
		fclose(first);
		return FALSE;
	}

	unsigned char first_buffer[8192];
	unsigned char second_buffer[8192];
	BOOL equal = TRUE;
	for (;;) {
		size_t first_count = fread(first_buffer, 1, sizeof(first_buffer), first);
		size_t second_count = fread(second_buffer, 1, sizeof(second_buffer), second);
		if (first_count != second_count || memcmp(first_buffer, second_buffer, first_count) != 0) {
			equal = FALSE;
			break;
		}
		if (first_count == 0) break;
	}

	fclose(second);
	fclose(first);
	return equal;
}

BOOL ensure_directory(const char* dir_path) {
	if (_mkdir(dir_path) == 0 || errno == EEXIST) {
		return TRUE;
	}
	log_msg("[ERROR] Failed to create directory: %s", dir_path);
	return FALSE;
}

BOOL set_environment_variable(const char* name, const char* value) {
	HKEY hkey = NULL;
	if (RegOpenKeyExA(HKEY_CURRENT_USER, "Environment", 0, KEY_SET_VALUE, &hkey) != ERROR_SUCCESS) {
		log_msg("[ERROR] Failed to open registry key for %s", name);
		return FALSE;
	}
	if (RegSetValueExA(hkey, name, 0, REG_SZ, (BYTE*)value, (DWORD)strlen(value) + 1) != ERROR_SUCCESS) {
		log_msg("[ERROR] Failed to set registry value for %s", name);
		RegCloseKey(hkey);
		return FALSE;
	}
	RegCloseKey(hkey);
	// The generated launcher sets these values explicitly before starting UT4.
	// Avoid broadcasting WM_SETTINGCHANGE, which can block on hung applications.
	log_msg("[OK] Set environment variable: %s=%s", name, value);
	return TRUE;
}

BOOL is_valid_relay_key(const char* key) {
	size_t len = strlen(key);
	if (len != 64) return FALSE;
	for (size_t i = 0; i < len; i++) {
		char c = key[i];
		BOOL is_hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
		if (!is_hex) return FALSE;
	}
	return TRUE;
}

void trim_user_input(char* value) {
	if (!value) return;
	size_t length = strlen(value);
	while (length > 0 && (value[length - 1] == '\n' || value[length - 1] == '\r' ||
		value[length - 1] == ' ' || value[length - 1] == '\t')) {
		value[--length] = '\0';
	}
	char* start = value;
	while (*start == ' ' || *start == '\t') ++start;
	if (start != value) memmove(value, start, strlen(start) + 1);
	length = strlen(value);
	if (length >= 2 && value[0] == '"' && value[length - 1] == '"') {
		memmove(value, value + 1, length - 2);
		value[length - 2] = '\0';
	}
}

BOOL read_relay_key_file(const char* path, char* key_buffer, size_t buffer_size) {
	FILE* file = NULL;
	if (!path || !*path || fopen_s(&file, path, "r") != 0 || file == NULL) return FALSE;
	char candidate[128] = { 0 };
	BOOL read = fgets(candidate, sizeof(candidate), file) != NULL;
	fclose(file);
	if (!read) return FALSE;
	trim_user_input(candidate);
	if (!is_valid_relay_key(candidate)) return FALSE;
	strcpy_s(key_buffer, buffer_size, candidate);
	return TRUE;
}

BOOL load_or_prompt_relay_key(const char* saved_key_file, char* key_buffer, size_t buffer_size) {
	if (read_relay_key_file(saved_key_file, key_buffer, buffer_size)) {
		log_msg("[OK] Loaded the existing relay key: %s", saved_key_file);
		return TRUE;
	}

	char environment_key[128] = { 0 };
	DWORD environment_length = GetEnvironmentVariableA("VIVOX_RELAY_KEY", environment_key,
		static_cast<DWORD>(sizeof(environment_key)));
	if (environment_length > 0 && environment_length < sizeof(environment_key)) {
		trim_user_input(environment_key);
		if (is_valid_relay_key(environment_key)) {
			strcpy_s(key_buffer, buffer_size, environment_key);
			log_msg("[OK] Loaded the relay key from the current user environment.");
			return TRUE;
		}
	}

	for (int attempt = 0; attempt < 5; ++attempt) {
		char input[MAX_PATH] = { 0 };
		printf("\nPaste the 64-character relay key, or paste the full path to relay-key.txt: ");
		if (fgets(input, sizeof(input), stdin) == NULL) return FALSE;
		trim_user_input(input);
		if (is_valid_relay_key(input)) {
			strcpy_s(key_buffer, buffer_size, input);
			return TRUE;
		}
		if (read_relay_key_file(input, key_buffer, buffer_size)) {
			log_msg("[OK] Loaded the relay key from: %s", input);
			return TRUE;
		}
		log_msg("[ERROR] Enter a 64-character hexadecimal key or a valid relay-key.txt path.");
	}
	return FALSE;
}

BOOL is_ut4_install_path(const char* path) {
	if (!path || !*path) return FALSE;
	char game_exe[MAX_PATH];
	char vivox_module[MAX_PATH];
	sprintf_s(game_exe, sizeof(game_exe), "%s\\Engine\\Binaries\\Win64\\UE4-Win64-Shipping.exe", path);
	sprintf_s(vivox_module, sizeof(vivox_module),
		"%s\\UnrealTournament\\Plugins\\NotForLicensees\\Vivox\\Binaries\\Win64\\UE4-Vivox-Win64-Shipping.dll", path);
	return GetFileAttributesA(game_exe) != INVALID_FILE_ATTRIBUTES &&
		GetFileAttributesA(vivox_module) != INVALID_FILE_ATTRIBUTES;
}

BOOL prompt_ut4_install_path(char* path_buffer, size_t buffer_size, const char* default_path) {
	for (int attempt = 0; attempt < 5; ++attempt) {
		printf("\nEnter the UT4 install root, or press Enter for the default:\n");
		printf("  Default: %s\n", default_path);
		printf("  Other example: D:\\Games\\UnrealTournament\n> ");
		if (fgets(path_buffer, static_cast<int>(buffer_size), stdin) == NULL) return FALSE;
		trim_user_input(path_buffer);
		if (path_buffer[0] == '\0') strcpy_s(path_buffer, buffer_size, default_path);
		size_t length = strlen(path_buffer);
		while (length > 3 && (path_buffer[length - 1] == '\\' || path_buffer[length - 1] == '/'))
			path_buffer[--length] = '\0';
		if (is_ut4_install_path(path_buffer)) return TRUE;
		log_msg("[ERROR] That folder does not contain UT4's Engine and Vivox plugin folders.");
	}
	return FALSE;
}

// Live testing confirmed both=true (bHasVoiceEnabled=true, bEnabled=true) is
// reproducible: it is the ONLY configuration that showed the speaking HUD
// icon, but it also reproducibly hangs the match (CreateSavedMove hitting
// its 96-move limit, recovering after tens of seconds, repeating) on every
// retest, independent of whether PTT was pressed. Both single-flag splits
// (v13, v14) failed to show the icon while still leaving the pipeline
// connected and emitting live participant-updated events, so neither flag
// alone is a safe partial win either way -- the hang is tied to UT4's own
// native/legacy OnlineSubsystem voice stack being active at all, not to a
// specific flag combination this project controls in isolation.
//
// Decision: disable UT4's native voice stack completely (both flags false)
// so the match stays stable, and keep the custom DLL/relay/audio path as
// the sole source of voice functionality -- it does not depend on either
// flag to capture, encode, relay, or play back audio; those flags only ever
// affected the Vivox *plugin's* bridge into UT4's own engine-level voice
// interface (PlayerState/IOnlineVoice), which is what the HUD icon reads.
// Re-enabling the icon therefore requires either patching the plugin/engine
// directly, or finding the specific engine entry point the icon is bound to
// that doesn't require the whole native voice stack running -- a separate,
// later investigation, not another Engine.ini permutation. UT4 can rewrite
// these values on exit, so apply the configuration idempotently before
// every launch.
BOOL write_ini_patch_script(const char* script_path) {
	FILE* file = NULL;
	if (fopen_s(&file, script_path, "w") != 0 || file == NULL) {
		log_msg("[ERROR] Failed to create ini patch script: %s", script_path);
		return FALSE;
	}
	fprintf(file, "$ErrorActionPreference = 'Stop'\n");
	fprintf(file, "$ini = Join-Path $env:USERPROFILE 'Documents\\UnrealTournament\\Saved\\Config\\WindowsNoEditor\\Engine.ini'\n");
	fprintf(file, "if (-not (Test-Path -LiteralPath $ini)) { exit 0 }\n");
	fprintf(file, "$content = [IO.File]::ReadAllText($ini)\n");
	fprintf(file, "$onlinePattern = '(?ms)(^\\[OnlineSubsystem\\]\\r?\\n(?:(?!^\\[).)*?^bHasVoiceEnabled\\s*=)[^\\r\\n]*'\n");
	fprintf(file, "$voicePattern = '(?ms)(^\\[Voice\\]\\r?\\n(?:(?!^\\[).)*?^bEnabled\\s*=)[^\\r\\n]*'\n");
	fprintf(file, "if ([regex]::IsMatch($content, $onlinePattern)) {\n");
	fprintf(file, "  $content = [regex]::Replace($content, $onlinePattern, '${1}false', 1)\n");
	fprintf(file, "} else { $content += \"`r`n[OnlineSubsystem]`r`nbHasVoiceEnabled=false`r`n\" }\n");
	fprintf(file, "if ([regex]::IsMatch($content, $voicePattern)) {\n");
	fprintf(file, "  $content = [regex]::Replace($content, $voicePattern, '${1}false', 1)\n");
	fprintf(file, "} else { $content += \"`r`n[Voice]`r`nbEnabled=false`r`n\" }\n");
	fprintf(file, "[IO.File]::WriteAllText($ini, $content, [Text.UTF8Encoding]::new($false))\n");
	fclose(file);
	log_msg("[OK] Created ini patch script: %s", script_path);
	return TRUE;
}

BOOL write_client_launcher(const char* launcher_path, const char* key_file, const char* game_exe_path, const char* ini_patch_script_path) {
	char game_directory[MAX_PATH];
	sprintf_s(game_directory, sizeof(game_directory), "%s", game_exe_path);
	char* game_directory_end = strrchr(game_directory, '\\');
	if (game_directory_end == NULL) {
		log_msg("[ERROR] Failed to resolve UT4 executable directory: %s", game_exe_path);
		return FALSE;
	}
	*game_directory_end = '\0';

	FILE* file = NULL;
	if (fopen_s(&file, launcher_path, "w") != 0 || file == NULL) {
		log_msg("[ERROR] Failed to create client launcher: %s", launcher_path);
		return FALSE;
	}

	fprintf(file, "@echo off\n");
	fprintf(file, "setlocal\n");
	fprintf(file, "if not exist \"%s\" (echo Relay key not found: %s & pause & exit /b 1)\n", key_file, key_file);
	fprintf(file, "set /p VIVOX_RELAY_KEY=<\"%s\"\n", key_file);
	fprintf(file, "set \"VIVOX_RELAY_HOST=%s\"\n", RELAY_HOST);
	fprintf(file, "set \"VIVOX_RELAY_PORT=%s\"\n", RELAY_PORT);
	// Keeps a diagnostic log at %TEMP%\vivox_stub_trace.log so connection
	// problems can be diagnosed without reinstalling. Safe to leave on while
	// this is still in limited testing; remove once the relay is stable.
	fprintf(file, "set \"VIVOX_STUB_TRACE=1\"\n");
	fprintf(file, "powershell -NoProfile -ExecutionPolicy Bypass -File \"%s\"\n", ini_patch_script_path);
	fprintf(file, "if errorlevel 1 (echo Failed to apply the UT4 voice configuration. & pause & exit /b 1)\n");
	fprintf(file, "if exist \"%%LOCALAPPDATA%%\\UT4VoiceClient\\voice_login.exe\" (\n");
	fprintf(file, "  \"%%LOCALAPPDATA%%\\UT4VoiceClient\\voice_login.exe\" --launch-game \"%s\"\n", game_exe_path);
	fprintf(file, ") else (\n");
	fprintf(file, "  start \"\" /d \"%s\" \"%s\" UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal\n", game_directory, game_exe_path);
	fprintf(file, ")\n");
	fprintf(file, "endlocal\n");
	fclose(file);
	log_msg("[OK] Created client launcher: %s", launcher_path);
	return TRUE;
}

BOOL create_desktop_shortcut(const char* shortcut_path, const char* launcher_path, const char* game_exe_path) {
	IShellLinkA* shell_link = NULL;
	IPersistFile* persist_file = NULL;
	HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
	BOOL initialized = SUCCEEDED(hr);
	if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) {
		log_msg("[ERROR] Failed to initialize shortcut support (HRESULT 0x%08lx)", (unsigned long)hr);
		return FALSE;
	}

	hr = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_IShellLinkA, (void**)&shell_link);
	if (SUCCEEDED(hr)) {
		hr = shell_link->SetPath("cmd.exe");
	}
	char arguments[MAX_PATH * 2];
	if (SUCCEEDED(hr)) {
		sprintf_s(arguments, sizeof(arguments), "/d /c \"\"%s\"\"", launcher_path);
		hr = shell_link->SetArguments(arguments);
	}
	if (SUCCEEDED(hr)) {
		char launcher_directory[MAX_PATH];
		sprintf_s(launcher_directory, sizeof(launcher_directory), "%s", launcher_path);
		char* launcher_directory_end = strrchr(launcher_directory, '\\');
		if (launcher_directory_end != NULL) {
			*launcher_directory_end = '\0';
		}
		hr = shell_link->SetWorkingDirectory(launcher_directory);
	}
	if (SUCCEEDED(hr)) {
		hr = shell_link->SetDescription("Start UT4 with voice relay configured");
	}
	if (SUCCEEDED(hr)) {
		hr = shell_link->SetIconLocation(game_exe_path, 0);
	}
	if (SUCCEEDED(hr)) {
		hr = shell_link->QueryInterface(IID_IPersistFile, (void**)&persist_file);
	}
	if (SUCCEEDED(hr)) {
		WCHAR wide_path[MAX_PATH];
		MultiByteToWideChar(CP_ACP, 0, shortcut_path, -1, wide_path, MAX_PATH);
		hr = persist_file->Save(wide_path, TRUE);
	}

	if (persist_file != NULL) persist_file->Release();
	if (shell_link != NULL) shell_link->Release();
	if (initialized) CoUninitialize();

	if (FAILED(hr)) {
		log_msg("[ERROR] Failed to create desktop shortcut (HRESULT 0x%08lx)", (unsigned long)hr);
		return FALSE;
	}
	log_msg("[OK] Created desktop shortcut: %s", shortcut_path);
	return TRUE;
}

int main(void) {
	printf("\n========================================\n");
	printf("UT4 Voice Client Installer\n");
	printf("Build: %s\n", INSTALLER_BUILD);
	printf("Relay: %s:%s\n", RELAY_HOST, RELAY_PORT);
	printf("========================================\n");

	char exe_path[MAX_PATH];
	if (GetModuleFileNameA(NULL, exe_path, MAX_PATH) == 0) {
		log_msg("[ERROR] Failed to get installer path");
		pause_for_enter("Installer cannot find its own directory.");
		return 1;
	}
	char* exe_dir_end = strrchr(exe_path, '\\');
	if (exe_dir_end == NULL) {
		log_msg("[ERROR] Failed to resolve installer directory");
		pause_for_enter("Installer path is invalid.");
		return 1;
	}
	*exe_dir_end = '\0';
	char package_dir[MAX_PATH];
	sprintf_s(package_dir, sizeof(package_dir), "%s", exe_path);

	char program_files[MAX_PATH];
	if (SHGetFolderPathA(NULL, CSIDL_PROGRAM_FILES, NULL, SHGFP_TYPE_CURRENT, program_files) != S_OK) {
		log_msg("[WARNING] Failed to get Program Files path; using installer folder as fallback");
		sprintf_s(program_files, sizeof(program_files), "%s", exe_path);
	}

	char default_ut4_path[MAX_PATH];
	sprintf_s(default_ut4_path, sizeof(default_ut4_path), "%s\\UnrealTournament", program_files);
	char ut4_path[MAX_PATH];
	printf("\nUT4 install root prompt:\n");
	if (!prompt_ut4_install_path(ut4_path, sizeof(ut4_path), default_ut4_path)) {
		log_msg("[ERROR] No valid Unreal Tournament 4 install root was provided.");
		pause_for_enter("Provide the folder containing both Engine and UnrealTournament, such as D:\\Games\\UnrealTournament.");
		return 1;
	}
	log_msg("[OK] UT4 install root: %s", ut4_path);

	char local_appdata[MAX_PATH];
	if (SHGetFolderPathA(NULL, CSIDL_LOCAL_APPDATA, NULL, SHGFP_TYPE_CURRENT, local_appdata) != S_OK) {
		log_msg("[ERROR] Failed to get LocalAppData path");
		return 1;
	}
	char key_dir[MAX_PATH];
	sprintf_s(key_dir, sizeof(key_dir), "%s\\UT4VoiceRelay", local_appdata);
	if (!ensure_directory(key_dir)) return 1;
	char key_file[MAX_PATH];
	sprintf_s(key_file, sizeof(key_file), "%s\\relay-key.txt", key_dir);

	char relay_key[128] = { 0 };
	if (!load_or_prompt_relay_key(key_file, relay_key, sizeof(relay_key))) {
		pause_for_enter("A valid relay key or relay-key.txt file is required to continue.");
		return 1;
	}

	printf("\n--- Installing Files ---\n");
	char vivox_dll_src[MAX_PATH];
	sprintf_s(vivox_dll_src, sizeof(vivox_dll_src), "%s\\vivoxsdk_x64.dll", package_dir);

	char plugin_module_path[MAX_PATH];
	sprintf_s(plugin_module_path, sizeof(plugin_module_path),
			  "%s\\UnrealTournament\\Plugins\\NotForLicensees\\Vivox\\Binaries\\Win64\\UE4-Vivox-Win64-Shipping.dll", ut4_path);
	char engine_module_path[MAX_PATH];
	sprintf_s(engine_module_path, sizeof(engine_module_path),
			  "%s\\Engine\\Binaries\\Win64\\UE4-Vivox-Win64-Shipping.dll", ut4_path);

	if (GetFileAttributesA(plugin_module_path) == INVALID_FILE_ATTRIBUTES) {
		log_msg("[ERROR] Original Vivox plugin module not found: %s", plugin_module_path);
		pause_for_enter("Could not find UT4's original Vivox plugin module. Verify the game files, then run this installer again.");
		return 1;
	}
	if (GetFileAttributesA(engine_module_path) == INVALID_FILE_ATTRIBUTES ||
		!files_equal(plugin_module_path, engine_module_path)) {
		log_msg("[INFO] Repairing the engine Vivox plugin module from UT4's original copy.");
		if (!copy_file(plugin_module_path, engine_module_path)) {
			pause_for_enter("Repairing the Vivox plugin module failed. Run the installer as Administrator.");
			return 1;
		}
		if (GetFileAttributesA(engine_module_path) == INVALID_FILE_ATTRIBUTES ||
			!files_equal(plugin_module_path, engine_module_path)) {
			pause_for_enter("The Vivox plugin module copy did not verify. Check antivirus protection and Program Files permissions.");
			return 1;
		}
		log_msg("[OK] Engine Vivox plugin module repaired and verified");
	} else {
		log_msg("[OK] Engine Vivox plugin module is intact");
	}

	// Only the plugin's SDK dependency is replaced with the relay-compatible DLL.
	char vivox_dll_path[MAX_PATH];
	sprintf_s(vivox_dll_path, sizeof(vivox_dll_path),
			  "%s\\UnrealTournament\\Plugins\\NotForLicensees\\Vivox\\Binaries\\Win64\\vivoxsdk_x64.dll", ut4_path);

	if (GetFileAttributesA(vivox_dll_path) == INVALID_FILE_ATTRIBUTES) {
		log_msg("[ERROR] Vivox plugin SDK location not found: %s", vivox_dll_path);
		pause_for_enter("Could not find the Vivox plugin's Binaries\\Win64 folder to install into.");
		return 1;
	}

	char vivox_dll_backup[MAX_PATH];
	sprintf_s(vivox_dll_backup, sizeof(vivox_dll_backup), "%s.original", vivox_dll_path);
	if (GetFileAttributesA(vivox_dll_backup) == INVALID_FILE_ATTRIBUTES) {
		CopyFileA(vivox_dll_path, vivox_dll_backup, FALSE);
		log_msg("[OK] Backed up original Vivox SDK to: %s", vivox_dll_backup);
	}

	if (GetFileAttributesA(vivox_dll_src) == INVALID_FILE_ATTRIBUTES) {
		log_msg("[ERROR] Missing bundled DLL in installer folder: %s", vivox_dll_src);
		pause_for_enter("The package is missing vivoxsdk_x64.dll next to the installer.");
		return 1;
	}

	if (!copy_file(vivox_dll_src, vivox_dll_path)) {
		pause_for_enter("Copying the DLL failed. Check that you have permission to write to the Vivox plugin's Binaries\\Win64 directory. Try running as Administrator.");
		return 1;
	}

	// The team-color mic overlay (NotifyTeamChanged hook + HUD icons) ships as
	// a version.dll proxy that side-loads from the game's own Engine\Binaries
	// directory. Without this file, voice audio still works but no mic icon
	// or team color ever renders - this is a separate DLL from vivoxsdk_x64.dll
	// and must be installed too.
	char overlay_dll_src[MAX_PATH];
	sprintf_s(overlay_dll_src, sizeof(overlay_dll_src), "%s\\version.dll", package_dir);
	char overlay_dll_path[MAX_PATH];
	sprintf_s(overlay_dll_path, sizeof(overlay_dll_path), "%s\\Engine\\Binaries\\Win64\\version.dll", ut4_path);

	if (GetFileAttributesA(overlay_dll_src) == INVALID_FILE_ATTRIBUTES) {
		log_msg("[ERROR] Missing bundled DLL in installer folder: %s", overlay_dll_src);
		pause_for_enter("The package is missing version.dll (team-color mic overlay) next to the installer.");
		return 1;
	}

	if (!copy_file(overlay_dll_src, overlay_dll_path)) {
		pause_for_enter("Copying version.dll failed. Check that you have permission to write to Engine\\Binaries\\Win64. Try running as Administrator.");
		return 1;
	}
	log_msg("[OK] Installed team-color mic overlay (version.dll)");

	FILE* kf = NULL;
	if (fopen_s(&kf, key_file, "w") != 0 || kf == NULL) {
		log_msg("[ERROR] Failed to write relay key file: %s", key_file);
		return 1;
	}
	fprintf(kf, "%s", relay_key);
	fclose(kf);
	log_msg("[OK] Saved relay key: %s", key_file);

	printf("\n--- Setting Environment Variables ---\n");
	set_environment_variable("VIVOX_RELAY_KEY", relay_key);
	set_environment_variable("VIVOX_RELAY_HOST", RELAY_HOST);
	set_environment_variable("VIVOX_RELAY_PORT", RELAY_PORT);
	SecureZeroMemory(relay_key, sizeof(relay_key));

	char game_exe_path[MAX_PATH];
	sprintf_s(game_exe_path, sizeof(game_exe_path), "%s\\Engine\\Binaries\\Win64\\UE4-Win64-Shipping.exe", ut4_path);
	if (GetFileAttributesA(game_exe_path) == INVALID_FILE_ATTRIBUTES) {
		log_msg("[WARNING] UT4 executable not found at expected path: %s", game_exe_path);
	}

	char launcher_path[MAX_PATH];
	sprintf_s(launcher_path, sizeof(launcher_path), "%s\\Start-UT4-Voice-Client.cmd", key_dir);
	char ini_patch_script_path[MAX_PATH];
	sprintf_s(ini_patch_script_path, sizeof(ini_patch_script_path), "%s\\Ensure-Voice-Ini.ps1", key_dir);
	if (!write_ini_patch_script(ini_patch_script_path)) {
		return 1;
	}
	if (!write_client_launcher(launcher_path, key_file, game_exe_path, ini_patch_script_path)) {
		return 1;
	}

	char desktop_dir[MAX_PATH];
	if (SHGetFolderPathA(NULL, CSIDL_DESKTOPDIRECTORY, NULL, SHGFP_TYPE_CURRENT, desktop_dir) == S_OK) {
		char shortcut_path[MAX_PATH];
		sprintf_s(shortcut_path, sizeof(shortcut_path), "%s\\UT4 Voice Client.lnk", desktop_dir);
		create_desktop_shortcut(shortcut_path, launcher_path, game_exe_path);
	}

	printf("\n--- Installation Complete ---\n");
	log_msg("[OK] Connected to relay: %s:%s", RELAY_HOST, RELAY_PORT);
	printf("\n--- Next Steps ---\n");
	printf("  1. Double-click the desktop shortcut: UT4 Voice Client\n");
	printf("  2. Or run: %s\n", launcher_path);
	printf("\n========================================\n");
	printf("Installation successful!\n");
	printf("========================================\n");

	pause_for_enter(NULL);
	return 0;
}
