#include <winsock2.h>
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <direct.h>
#include <ctime>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")

// Host IP - configured for the game server host
#define HOST_IP "158.120.66.6"
#define HOST_PORT "52020"

void log_msg(const char* fmt, ...) {
	va_list args;
	va_start(args, fmt);
	char buf[512];
	vsnprintf_s(buf, sizeof(buf), sizeof(buf) - 1, fmt, args);
	va_end(args);
	printf("%s\n", buf);
}

BOOL copy_file(const char* source, const char* dest) {
	if (CopyFileA(source, dest, FALSE)) {
		log_msg("[OK] Copied %s", dest);
		return TRUE;
	}
	log_msg("[ERROR] Failed to copy %s to %s (error %lu)", source, dest, GetLastError());
	return FALSE;
}

BOOL ensure_directory(const char* dir_path) {
	if (_mkdir(dir_path) == 0 || errno == EEXIST) {
		return TRUE;
	}
	log_msg("[ERROR] Failed to create directory: %s", dir_path);
	return FALSE;
}

BOOL set_environment_variable(const char* name, const char* value, BOOL system_wide) {
	HKEY hkey = NULL;
	const char* subkey = system_wide
		? "SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"
		: "Environment";
	HKEY root = system_wide ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;

	if (RegOpenKeyExA(root, subkey, 0, KEY_SET_VALUE, &hkey) != ERROR_SUCCESS) {
		log_msg("[ERROR] Failed to open registry key for %s", name);
		return FALSE;
	}

	if (RegSetValueExA(hkey, name, 0, REG_SZ, (BYTE*)value, (DWORD)strlen(value) + 1) != ERROR_SUCCESS) {
		log_msg("[ERROR] Failed to set registry value for %s", name);
		RegCloseKey(hkey);
		return FALSE;
	}

	RegCloseKey(hkey);

	if (system_wide) {
		SendMessageTimeout(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)"Environment",
						  SMTO_BLOCK, 10000, NULL);
	}

	log_msg("[OK] Set environment variable: %s=%s", name, value);
	return TRUE;
}

BOOL generate_relay_key(const char* key_file) {
	FILE* file = NULL;
	errno_t err = fopen_s(&file, key_file, "r");
	if (err == 0 && file) {
		fclose(file);
		log_msg("[OK] Relay key already exists: %s", key_file);
		return TRUE;
	}

	char key[65] = { 0 };
	for (int i = 0; i < 32; i++) {
		int byte = rand() % 256;
		sprintf_s(key + i * 2, 3, "%02x", byte);
	}

	err = fopen_s(&file, key_file, "w");
	if (err != 0 || !file) {
		log_msg("[ERROR] Failed to create key file: %s", key_file);
		return FALSE;
	}

	fprintf(file, "%s", key);
	fclose(file);

	log_msg("[OK] Generated relay key: %s", key_file);
	return TRUE;
}

BOOL write_host_launcher(const char* launcher_path, const char* relay_exe_path, const char* game_exe_path) {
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
		log_msg("[ERROR] Failed to create host launcher: %s", launcher_path);
		return FALSE;
	}

	fprintf(file, "@echo off\n");
	fprintf(file, "setlocal\n");
	fprintf(file, "set \"KEYFILE=%%LOCALAPPDATA%%\\UT4VoiceRelay\\relay-key.txt\"\n");
	fprintf(file, "if not exist \"%%KEYFILE%%\" (echo Relay key not found: %%KEYFILE%% & pause & exit /b 1)\n");
	fprintf(file, "set /p VIVOX_RELAY_KEY=<\"%%KEYFILE%%\"\n");
	fprintf(file, "set \"VIVOX_RELAY_HOST=%s\"\n", HOST_IP);
	fprintf(file, "set \"VIVOX_RELAY_PORT=%s\"\n", HOST_PORT);
	fprintf(file, "echo Starting encrypted voice relay for public address %s:%s\n", HOST_IP, HOST_PORT);
	fprintf(file, "start \"UT4 Voice Relay\" /min \"%s\" %s 0.0.0.0\n", relay_exe_path, HOST_PORT);
	fprintf(file, "timeout /t 2 /nobreak >nul\n");
	fprintf(file, "start \"Unreal Tournament 4\" /d \"%s\" \"%s\" UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal\n", game_directory, game_exe_path);
	fprintf(file, "endlocal\n");
	fclose(file);
	log_msg("[OK] Created host launcher: %s", launcher_path);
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
		hr = shell_link->SetDescription("Start UT4 with the voice relay as HOST");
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

	if (persist_file != NULL) {
		persist_file->Release();
	}
	if (shell_link != NULL) {
		shell_link->Release();
	}
	if (initialized) {
		CoUninitialize();
	}
	if (FAILED(hr)) {
		log_msg("[ERROR] Failed to create desktop shortcut (HRESULT 0x%08lx)", (unsigned long)hr);
		return FALSE;
	}
	log_msg("[OK] Created desktop shortcut: %s", shortcut_path);
	return TRUE;
}

BOOL test_relay_on_port(int port) {
	WSADATA wsa_data;
	if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {
		log_msg("[WARNING] WSAStartup failed, skipping relay test");
		return TRUE;
	}

	SOCKET test_sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (test_sock == INVALID_SOCKET) {
		WSACleanup();
		return FALSE;
	}

	struct sockaddr_in addr;
	addr.sin_family = AF_INET;
	addr.sin_port = htons(port);
	addr.sin_addr.s_addr = inet_addr("127.0.0.1");

	int result = connect(test_sock, (struct sockaddr*)&addr, sizeof(addr));
	closesocket(test_sock);
	WSACleanup();

	if (result == 0) {
		log_msg("[OK] Relay is listening on port %d", port);
		return TRUE;
	}

	log_msg("[WARNING] Relay not responding on port %d (may still be starting)", port);
	return TRUE;
}

BOOL prompt_host_or_client(BOOL* is_host) {
	printf("\n========================================\n");
	printf("UT4 Voice Relay - Configuration\n");
	printf("========================================\n\n");
	printf("Select installation mode:\n\n");
	printf("  1. Host   - Run the relay server on this machine\n");
	printf("             Other players will connect to you\n");
	printf("             (Choose this if you're hosting)\n\n");
	printf("  2. Client - Connect to a relay server on another machine\n");
	printf("             Enter the host IP address when prompted\n");
	printf("             (Choose this if someone else is hosting)\n\n");
	printf("Enter your choice (1 or 2): ");

	int choice;
	if (scanf_s("%d", &choice) != 1) {
		log_msg("[ERROR] Invalid input");
		int ch;
		while ((ch = getchar()) != '\n' && ch != EOF) {
		}
		return FALSE;
	}

	int ch;
	while ((ch = getchar()) != '\n' && ch != EOF) {
	}

	if (choice == 1) {
		*is_host = TRUE;
		return TRUE;
	} else if (choice == 2) {
		*is_host = FALSE;
		return TRUE;
	}

	log_msg("[ERROR] Invalid choice. Please enter 1 or 2.");
	return FALSE;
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

void prompt_relay_host(char* host_buffer, size_t buffer_size) {
	printf("\nEnter relay server IP address (e.g., 192.168.1.100): ");
	if (fgets(host_buffer, (int)buffer_size, stdin)) {
		// Remove newline
		size_t len = strlen(host_buffer);
		if (len > 0 && host_buffer[len - 1] == '\n') {
			host_buffer[len - 1] = '\0';
		}
	}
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

int main(int argc, char* argv[]) {
	printf("\n========================================\n");
	printf("UT4 Voice Relay Installer\n");
	printf("========================================\n");

	srand((unsigned)time(NULL));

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

	// Prompt for host or client mode
	BOOL is_host = TRUE;
	if (!prompt_host_or_client(&is_host)) {
		return 1;
	}

	char relay_host[256];
	if (is_host) {
		// Use the configured HOST IP
		strcpy_s(relay_host, sizeof(relay_host), HOST_IP);
	} else {
		// Prompt for relay server IP
		strcpy_s(relay_host, sizeof(relay_host), "127.0.0.1");
		prompt_relay_host(relay_host, sizeof(relay_host));
		if (strlen(relay_host) == 0) {
			log_msg("[ERROR] No relay server IP provided");
			return 1;
		}
	}



	char relay_install_dir[MAX_PATH];
	sprintf_s(relay_install_dir, sizeof(relay_install_dir),
			  "%s\\UT4VoiceRelay", program_files);

	char local_appdata[MAX_PATH];
	if (SHGetFolderPathA(NULL, CSIDL_LOCAL_APPDATA, NULL, SHGFP_TYPE_CURRENT, local_appdata) != S_OK) {
		log_msg("[ERROR] Failed to get LocalAppData path");
		return 1;
	}

	char key_dir[MAX_PATH];
	sprintf_s(key_dir, sizeof(key_dir), "%s\\UT4VoiceRelay", local_appdata);

	printf("\n--- Installation Directories ---\n");
	log_msg("UT4 Path: %s", ut4_path);
	log_msg("Relay Install: %s", relay_install_dir);
	log_msg("Key Location: %s", key_dir);

	printf("\n--- Creating Directories ---\n");
	if (!ensure_directory(relay_install_dir) || !ensure_directory(key_dir)) {
		return 1;
	}

	printf("\n--- Installing Files ---\n");
	char vivox_dll_src[MAX_PATH];
	sprintf_s(vivox_dll_src, sizeof(vivox_dll_src), "%s\\vivoxsdk_x64.dll", package_dir);

	// IMPORTANT: Only the Vivox PLUGIN's own vivoxsdk_x64.dll is replaced here.
	// The engine copy (Engine\Binaries\Win64\UE4-Vivox-Win64-Shipping.dll) is the
	// real UE4 plugin module and must NEVER be touched - overwriting it breaks
	// the engine's plugin loader ("module does not appear to be compatible").
	char vivox_dll_path[MAX_PATH];
	sprintf_s(vivox_dll_path, sizeof(vivox_dll_path),
			  "%s\\UnrealTournament\\Plugins\\NotForLicensees\\Vivox\\Binaries\\Win64\\vivoxsdk_x64.dll", ut4_path);

	if (GetFileAttributesA(vivox_dll_path) == INVALID_FILE_ATTRIBUTES) {
		log_msg("[ERROR] Vivox plugin SDK location not found: %s", vivox_dll_path);
		log_msg("[INFO] Your UT4 install may use a different plugin layout.");
		pause_for_enter("Could not find the Vivox plugin's Binaries\\Win64 folder to install into.");
		return 1;
	}

	char vivox_dll_backup[MAX_PATH];
	sprintf_s(vivox_dll_backup, sizeof(vivox_dll_backup), "%s.original", vivox_dll_path);
	if (GetFileAttributesA(vivox_dll_backup) == INVALID_FILE_ATTRIBUTES) {
		// Only back up the first time, so we never overwrite a genuine original
		// with a previously-installed stub copy.
		CopyFileA(vivox_dll_path, vivox_dll_backup, FALSE);
		log_msg("[OK] Backed up original Vivox SDK to: %s", vivox_dll_backup);
	}

	if (GetFileAttributesA(vivox_dll_src) == INVALID_FILE_ATTRIBUTES) {
		log_msg("[ERROR] Missing bundled DLL in installer folder: %s", vivox_dll_src);
		log_msg("[INFO] The installer must be run from the extracted standalone package.");
		pause_for_enter("The standalone package is missing vivoxsdk_x64.dll next to the installer.");
		return 1;
	}

	if (!copy_file(vivox_dll_src, vivox_dll_path)) {
		log_msg("[ERROR] Failed to copy vivoxsdk_x64.dll");
		log_msg("[INFO] Source: %s", vivox_dll_src);
		pause_for_enter("Copying the DLL failed. Check that UT4 is installed and you have permission to write to the Vivox plugin's Binaries\\Win64 directory.");
		return 1;
	}

	char relay_exe_src[MAX_PATH];
	sprintf_s(relay_exe_src, sizeof(relay_exe_src), "%s\\relay_server.exe", package_dir);

	char relay_exe_path[MAX_PATH];
	sprintf_s(relay_exe_path, sizeof(relay_exe_path),
			  "%s\\relay_server.exe", relay_install_dir);

	if (GetFileAttributesA(relay_exe_src) == INVALID_FILE_ATTRIBUTES) {
		log_msg("[ERROR] Missing bundled relay server in installer folder: %s", relay_exe_src);
		log_msg("[INFO] The installer must be run from the extracted standalone package.");
		pause_for_enter("The standalone package is missing relay_server.exe next to the installer.");
		return 1;
	}

	if (!copy_file(relay_exe_src, relay_exe_path)) {
		log_msg("[ERROR] Failed to copy relay_server.exe");
		log_msg("[INFO] Source: %s", relay_exe_src);
		pause_for_enter("Copying the relay server failed. Check that you have permission to write to C:\\Program Files\\UT4VoiceRelay.");
		return 1;
	}

	char game_exe_path[MAX_PATH];
	sprintf_s(game_exe_path, sizeof(game_exe_path), "%s\\Engine\\Binaries\\Win64\\UE4-Win64-Shipping.exe", ut4_path);
	char launcher_path[MAX_PATH];
	sprintf_s(launcher_path, sizeof(launcher_path), "%s\\Start-UT4-Voice-Host.cmd", relay_install_dir);
	if (!write_host_launcher(launcher_path, relay_exe_path, game_exe_path)) {
		return 1;
	}

	printf("\n--- Generating Relay Key ---\n");
	char key_file[MAX_PATH];
	sprintf_s(key_file, sizeof(key_file), "%s\\relay-key.txt", key_dir);

	if (!generate_relay_key(key_file)) {
		return 1;
	}

	char relay_key[128] = { 0 };
	FILE* key_handle = NULL;
	errno_t key_err = fopen_s(&key_handle, key_file, "r");
	if (key_err != 0 || key_handle == NULL) {
		log_msg("[ERROR] Failed to read generated relay key: %s", key_file);
		return 1;
	}
	if (fgets(relay_key, sizeof(relay_key), key_handle) == NULL) {
		log_msg("[ERROR] Relay key file is empty: %s", key_file);
		fclose(key_handle);
		return 1;
	}
	fclose(key_handle);
	relay_key[strcspn(relay_key, "\r\n")] = '\0';

	printf("\n--- Setting Environment Variables ---\n");
	if (!set_environment_variable("VIVOX_RELAY_KEY", relay_key, FALSE) ||
		!set_environment_variable("VIVOX_RELAY_HOST", relay_host, FALSE) ||
		!set_environment_variable("VIVOX_RELAY_PORT", "52020", FALSE)) {
		return 1;
	}

	printf("\n--- Installation Complete ---\n");
	log_msg("[OK] Voice relay is configured and ready");
	log_msg("[INFO] Relay Host: %s", relay_host);
	log_msg("[INFO] Relay Port: 52020");

	if (is_host) {
		log_msg("[INFO] You are running in HOST mode");
		log_msg("[INFO] Your PUBLIC IP: %s", HOST_IP);
		log_msg("[INFO] Share this IP with other players: %s:52020", HOST_IP);
		log_msg("[INFO] Start the relay with:");
		log_msg("[INFO]   %s 52020 0.0.0.0", relay_exe_path);
		log_msg("[INFO] NOTE: Port forwarding may be required on your router");
		log_msg("[INFO] Forward port 52020 to your computer for internet play");
	} else {
		log_msg("[INFO] You are running in CLIENT mode");
		log_msg("[INFO] Connected to relay at: %s:52020", relay_host);
		log_msg("[INFO] The relay server must be running for voice to work");
	}

	log_msg("[INFO] Relay key stored at: %s", key_file);

	if (is_host) {
		char desktop_dir[MAX_PATH];
		if (SHGetFolderPathA(NULL, CSIDL_DESKTOPDIRECTORY, NULL, SHGFP_TYPE_CURRENT, desktop_dir) == S_OK) {
			char shortcut_path[MAX_PATH];
			sprintf_s(shortcut_path, sizeof(shortcut_path), "%s\\UT4 Voice Host.lnk", desktop_dir);
			create_desktop_shortcut(shortcut_path, launcher_path, game_exe_path);
		}
	}

	printf("\n--- Next Steps ---\n");
	if (is_host) {
		printf("  1. Double-click the desktop shortcut: UT4 Voice Host\n");
		printf("  2. Or run: %s\n", launcher_path);
	} else {
		printf("  Launch Unreal Tournament 4 normally.\n");
	}

	printf("\n========================================\n");
	printf("Installation successful!\n");
	printf("========================================\n");
	pause_for_enter("Installation completed.");
	return 0;
}
