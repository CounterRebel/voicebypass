// UT4 Voice Relay - Client Installer
// Configures a player's PC to connect to an already-running relay server
// (hosted on a VPS). Does NOT install or run a relay server itself.
#include <winsock2.h>
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <direct.h>
#include <ctype.h>

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")

// Baked-in relay server address. Update these two lines and rebuild if the
// relay ever moves to a different VPS/IP.
#define RELAY_HOST "45.66.136.15"
#define RELAY_PORT "52020"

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
	SendMessageTimeout(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)"Environment", SMTO_BLOCK, 10000, NULL);
	log_msg("[OK] Set environment variable: %s", name);
	return TRUE;
}

BOOL is_valid_relay_key(const char* key) {
	size_t len = strlen(key);
	if (len != 64) return FALSE;
	for (size_t i = 0; i < len; i++) {
		if (!isxdigit((unsigned char)key[i])) return FALSE;
	}
	return TRUE;
}

void prompt_relay_key(char* key_buffer, size_t buffer_size) {
	for (;;) {
		printf("\nEnter the 64-character relay key (provided by your host): ");
		if (!fgets(key_buffer, (int)buffer_size, stdin)) {
			key_buffer[0] = '\0';
			return;
		}
		size_t len = strlen(key_buffer);
		while (len > 0 && (key_buffer[len - 1] == '\n' || key_buffer[len - 1] == '\r' || key_buffer[len - 1] == ' ')) {
			key_buffer[--len] = '\0';
		}
		if (is_valid_relay_key(key_buffer)) {
			return;
		}
		printf("[ERROR] That is not a valid 64-character hex key. Please try again.\n");
	}
}

void prompt_ut4_install_path(char* path_buffer, size_t buffer_size) {
	printf("\nEnter the Unreal Tournament 4 install path (example: C:\\Program Files\\UnrealTournament): ");
	fgets(path_buffer, (int)buffer_size, stdin);
	size_t len = strlen(path_buffer);
	if (len > 0 && path_buffer[len - 1] == '\n') {
		path_buffer[len - 1] = '\0';
	}
	if (len > 1 && path_buffer[len - 2] == '\r') {
		path_buffer[len - 2] = '\0';
	}
}

BOOL write_client_launcher(const char* launcher_path, const char* key_file, const char* game_exe_path) {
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
	fprintf(file, "start \"\" /d \"%s\" \"%s\" UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal\n", game_directory, game_exe_path);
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
		hr = shell_link->SetDescription("Start UT4 connected to the voice relay");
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
	printf("UT4 Voice Relay - Client Setup\n");
	printf("========================================\n");
	printf("This configures your PC to connect to the voice relay at\n");
	printf("%s:%s\n", RELAY_HOST, RELAY_PORT);

	char program_files[MAX_PATH];
	if (SHGetFolderPathA(NULL, CSIDL_PROGRAM_FILES, NULL, SHGFP_TYPE_CURRENT, program_files) != S_OK) {
		log_msg("[ERROR] Failed to get Program Files path");
		pause_for_enter("Could not resolve Program Files.");
		return 1;
	}

	char ut4_path[MAX_PATH];
	sprintf_s(ut4_path, sizeof(ut4_path), "%s\\UnrealTournament", program_files);
	if (GetFileAttributesA(ut4_path) == INVALID_FILE_ATTRIBUTES) {
		log_msg("[WARNING] UT4 not found at the default path: %s", ut4_path);
		printf("\nCould not find Unreal Tournament 4 in the default location.\n");
		char prompt_path[MAX_PATH] = { 0 };
		prompt_ut4_install_path(prompt_path, sizeof(prompt_path));
		if (strlen(prompt_path) == 0 || GetFileAttributesA(prompt_path) == INVALID_FILE_ATTRIBUTES) {
			log_msg("[ERROR] No valid Unreal Tournament 4 install path was provided.");
			pause_for_enter("Please install Unreal Tournament 4 or provide the correct install folder.");
			return 1;
		}
		sprintf_s(ut4_path, sizeof(ut4_path), "%s", prompt_path);
	}

	char game_exe_path[MAX_PATH];
	sprintf_s(game_exe_path, sizeof(game_exe_path), "%s\\Engine\\Binaries\\Win64\\UE4-Win64-Shipping.exe", ut4_path);
	if (GetFileAttributesA(game_exe_path) == INVALID_FILE_ATTRIBUTES) {
		log_msg("[ERROR] UT4 executable not found: %s", game_exe_path);
		pause_for_enter("Could not find the UT4 game executable at the expected path.");
		return 1;
	}

	char relay_key[128] = { 0 };
	prompt_relay_key(relay_key, sizeof(relay_key));
	if (strlen(relay_key) == 0) {
		log_msg("[ERROR] No relay key provided");
		pause_for_enter("A relay key is required to connect.");
		return 1;
	}

	char client_dir[MAX_PATH];
	char* local_appdata = NULL;
	size_t local_appdata_len = 0;
	if (_dupenv_s(&local_appdata, &local_appdata_len, "LOCALAPPDATA") != 0 || local_appdata == NULL) {
		log_msg("[ERROR] Failed to resolve LOCALAPPDATA");
		pause_for_enter("Could not resolve your local app data folder.");
		return 1;
	}
	sprintf_s(client_dir, sizeof(client_dir), "%s\\UT4VoiceRelay", local_appdata);
	free(local_appdata);

	printf("\n--- Creating Directories ---\n");
	if (!ensure_directory(client_dir)) {
		pause_for_enter("Failed to create configuration folder.");
		return 1;
	}

	char key_file[MAX_PATH];
	sprintf_s(key_file, sizeof(key_file), "%s\\relay-key.txt", client_dir);
	FILE* file = NULL;
	if (fopen_s(&file, key_file, "w") != 0 || file == NULL) {
		log_msg("[ERROR] Failed to write relay key file: %s", key_file);
		pause_for_enter("Failed to save the relay key.");
		return 1;
	}
	fprintf(file, "%s", relay_key);
	fclose(file);
	log_msg("[OK] Saved relay key: %s", key_file);

	printf("\n--- Setting Environment Variables ---\n");
	if (!set_environment_variable("VIVOX_RELAY_KEY", relay_key) ||
		!set_environment_variable("VIVOX_RELAY_HOST", RELAY_HOST) ||
		!set_environment_variable("VIVOX_RELAY_PORT", RELAY_PORT)) {
		pause_for_enter("Failed to configure environment variables.");
		return 1;
	}
	SecureZeroMemory(relay_key, sizeof(relay_key));

	char launcher_path[MAX_PATH];
	sprintf_s(launcher_path, sizeof(launcher_path), "%s\\Start-UT4-Voice-Client.cmd", client_dir);
	if (!write_client_launcher(launcher_path, key_file, game_exe_path)) {
		pause_for_enter("Failed to create the client launcher.");
		return 1;
	}

	char desktop_dir[MAX_PATH];
	if (SHGetFolderPathA(NULL, CSIDL_DESKTOPDIRECTORY, NULL, SHGFP_TYPE_CURRENT, desktop_dir) == S_OK) {
		char shortcut_path[MAX_PATH];
		sprintf_s(shortcut_path, sizeof(shortcut_path), "%s\\UT4 Voice Client.lnk", desktop_dir);
		create_desktop_shortcut(shortcut_path, launcher_path, game_exe_path);
	}

	printf("\n========================================\n");
	printf("Setup complete!\n");
	printf("========================================\n");
	printf("Relay server: %s:%s\n", RELAY_HOST, RELAY_PORT);
	printf("\nLaunch UT4 using the new desktop shortcut: UT4 Voice Client\n");

	pause_for_enter(NULL);
	return 0;
}
