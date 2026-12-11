#include <windows.h>
#include <bcrypt.h>
#include <shlobj.h>
#include <cstdio>
#include <cstring>
#include <cctype>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "shell32.lib")

namespace {
constexpr const char* kBuild = "Relay-Repair-v23-Backpressure-20261210";
constexpr const char* kTaskName = "UT4 Voice Relay";

bool ensure_directory(const char* path) {
	if (CreateDirectoryA(path, nullptr) || GetLastError() == ERROR_ALREADY_EXISTS) return true;
	std::printf("[ERROR] Could not create %s (error %lu)\n", path, GetLastError());
	return false;
}

bool valid_key(const char* key) {
	if (std::strlen(key) != 64) return false;
	for (const unsigned char* p = reinterpret_cast<const unsigned char*>(key); *p; ++p) {
		if (!std::isxdigit(*p)) return false;
	}
	return true;
}

bool generate_key(char* key, size_t capacity) {
	if (capacity < 65) return false;
	unsigned char bytes[32]{};
	if (BCryptGenRandom(nullptr, bytes, sizeof(bytes), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return false;
	static const char hex[] = "0123456789abcdef";
	for (size_t i = 0; i < sizeof(bytes); ++i) {
		key[i * 2] = hex[bytes[i] >> 4];
		key[i * 2 + 1] = hex[bytes[i] & 0x0f];
	}
	key[64] = '\0';
	return true;
}

bool read_key(const char* path, char* key, size_t capacity) {
	FILE* file = nullptr;
	if (fopen_s(&file, path, "r") != 0 || !file) return false;
	bool ok = std::fgets(key, static_cast<int>(capacity), file) != nullptr;
	std::fclose(file);
	if (!ok) return false;
	key[std::strcspn(key, "\r\n ")] = '\0';
	return valid_key(key);
}

bool write_key(const char* path, const char* key) {
	FILE* file = nullptr;
	if (fopen_s(&file, path, "w") != 0 || !file) return false;
	bool ok = std::fprintf(file, "%s\n", key) > 0;
	std::fclose(file);
	return ok;
}

bool write_launcher(const char* path, const char* exe, const char* keyFile, const char* logFile) {
	FILE* file = nullptr;
	if (fopen_s(&file, path, "w") != 0 || !file) return false;
	std::fprintf(file,
		"@echo off\r\n"
		"setlocal\r\n"
		"if not exist \"%s\" exit /b 2\r\n"
		"set /p VIVOX_RELAY_KEY=<\"%s\"\r\n"
		"\"%s\" 52020 0.0.0.0 >>\"%s\" 2>&1\r\n",
		keyFile, keyFile, exe, logFile);
	std::fclose(file);
	return true;
}

int run_command(const char* command) {
	STARTUPINFOA startup{};
	startup.cb = sizeof(startup);
	PROCESS_INFORMATION process{};
	char mutableCommand[2048]{};
	strcpy_s(mutableCommand, command);
	if (!CreateProcessA(nullptr, mutableCommand, nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
		nullptr, nullptr, &startup, &process)) return -1;
	WaitForSingleObject(process.hProcess, INFINITE);
	DWORD exitCode = 1;
	GetExitCodeProcess(process.hProcess, &exitCode);
	CloseHandle(process.hThread);
	CloseHandle(process.hProcess);
	return static_cast<int>(exitCode);
}

void wait_for_enter() {
	std::printf("\nPress Enter to exit...\n");
	std::fflush(stdout);
	int ch;
	while ((ch = std::getchar()) != '\n' && ch != EOF) {}
}
}

int main() {
	std::printf("\n========================================\n");
	std::printf("UT4 Voice Relay Server Installer\n");
	std::printf("Build: %s\n", kBuild);
	std::printf("========================================\n\n");

	if (!IsUserAnAdmin()) {
		std::printf("[ERROR] Right-click this installer and select Run as administrator.\n");
		wait_for_enter();
		return 1;
	}

	char packagePath[MAX_PATH]{};
	GetModuleFileNameA(nullptr, packagePath, MAX_PATH);
	char* slash = std::strrchr(packagePath, '\\');
	if (!slash) return 1;
	*slash = '\0';

	char sourceExe[MAX_PATH]{};
	sprintf_s(sourceExe, "%s\\relay_server.exe", packagePath);
	if (GetFileAttributesA(sourceExe) == INVALID_FILE_ATTRIBUTES) {
		std::printf("[ERROR] relay_server.exe must be next to this installer.\n");
		wait_for_enter();
		return 1;
	}

	char programFiles[MAX_PATH]{};
	char programData[MAX_PATH]{};
	if (SHGetFolderPathA(nullptr, CSIDL_PROGRAM_FILES, nullptr, SHGFP_TYPE_CURRENT, programFiles) != S_OK ||
		SHGetFolderPathA(nullptr, CSIDL_COMMON_APPDATA, nullptr, SHGFP_TYPE_CURRENT, programData) != S_OK) {
		std::printf("[ERROR] Could not resolve Windows installation folders.\n");
		return 1;
	}

	char installDir[MAX_PATH]{};
	char dataDir[MAX_PATH]{};
	sprintf_s(installDir, "%s\\UT4VoiceRelay", programFiles);
	sprintf_s(dataDir, "%s\\UT4VoiceRelay", programData);
	if (!ensure_directory(installDir) || !ensure_directory(dataDir)) return 1;

	char installedExe[MAX_PATH]{};
	char launcher[MAX_PATH]{};
	char keyFile[MAX_PATH]{};
	char logFile[MAX_PATH]{};
	sprintf_s(installedExe, "%s\\relay_server.exe", installDir);
	sprintf_s(launcher, "%s\\Start-Relay.cmd", installDir);
	sprintf_s(keyFile, "%s\\relay-key.txt", dataDir);
	sprintf_s(logFile, "%s\\relay.log", dataDir);

	char endCommand[512]{};
	sprintf_s(endCommand, "schtasks.exe /End /TN \"%s\"", kTaskName);
	run_command(endCommand);
	Sleep(500);

	if (!CopyFileA(sourceExe, installedExe, FALSE)) {
		std::printf("[ERROR] Could not install relay_server.exe (error %lu).\n", GetLastError());
		wait_for_enter();
		return 1;
	}

	char key[128]{};
	if (read_key(keyFile, key, sizeof(key))) {
		std::printf("[OK] Preserved the existing relay key.\n");
	} else {
		std::printf("Enter the existing 64-character relay key.\n");
		std::printf("Leave blank only for a new server to generate a new key: ");
		if (!std::fgets(key, sizeof(key), stdin)) return 1;
		key[std::strcspn(key, "\r\n ")] = '\0';
		if (key[0] == '\0') {
			if (!generate_key(key, sizeof(key))) {
				std::printf("[ERROR] Could not generate a secure relay key.\n");
				return 1;
			}
			std::printf("[OK] Generated a new relay key. Clients must use this key.\n");
		} else if (!valid_key(key)) {
			std::printf("[ERROR] The relay key must be exactly 64 hexadecimal characters.\n");
			wait_for_enter();
			return 1;
		}
		if (!write_key(keyFile, key)) {
			std::printf("[ERROR] Could not save the relay key.\n");
			return 1;
		}
	}

	if (!write_launcher(launcher, installedExe, keyFile, logFile)) {
		std::printf("[ERROR] Could not create the relay launcher.\n");
		return 1;
	}

	char aclCommand[1024]{};
	sprintf_s(aclCommand,
		"icacls.exe \"%s\" /inheritance:r /grant:r \"SYSTEM:F\" \"Administrators:F\"",
		keyFile);
	if (run_command(aclCommand) != 0) {
		std::printf("[WARN] The relay key file permissions could not be tightened automatically.\n");
	}

	char taskCommand[2048]{};
	sprintf_s(taskCommand,
		"schtasks.exe /Create /F /TN \"%s\" /SC ONSTART /RU SYSTEM /RL HIGHEST /TR \"\\\"%s\\\"\"",
		kTaskName, launcher);
	if (run_command(taskCommand) != 0) {
		std::printf("[ERROR] Could not create the scheduled task.\n");
		wait_for_enter();
		return 1;
	}

	char startCommand[512]{};
	sprintf_s(startCommand, "schtasks.exe /Run /TN \"%s\"", kTaskName);
	if (run_command(startCommand) != 0) {
		std::printf("[ERROR] The scheduled task was created but could not be started.\n");
		wait_for_enter();
		return 1;
	}

	std::printf("\n[OK] Relay installed and started on TCP port 52020.\n");
	std::printf("[INFO] Scheduled task: %s\n", kTaskName);
	std::printf("[INFO] Relay log: %s\n", logFile);
	std::printf("[INFO] Relay key: %s\n", keyFile);
	std::printf("[IMPORTANT] Give the same relay key to every client installer.\n");
	wait_for_enter();
	return 0;
}
