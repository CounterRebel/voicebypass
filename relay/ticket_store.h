// Local persistence for a per-account relay ticket (relay/ticket.h). A ticket
// is short-lived and already signed by the separate ticket-issuing service,
// so this header is not what makes it safe to trust -- it only keeps a live
// ticket from sitting on disk as plaintext between runs, by encrypting it at
// rest with Windows DPAPI, scoped to the current Windows user. A ticket
// protected this way cannot be copied to another machine or another Windows
// account and still decrypt there.
#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dpapi.h>
#pragma comment(lib, "crypt32.lib")

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace voice_relay {

class TicketStore {
public:
	// %LOCALAPPDATA%\UT4VoiceRelay\relay-ticket.bin, matching the existing
	// relay-key.txt location convention (see relay/README.txt). Returns an
	// empty string if LOCALAPPDATA cannot be resolved; callers must treat
	// that like any other save()/load() failure, not retry with it.
	static std::string default_path() {
		char* localAppData = nullptr;
		std::size_t length = 0;
		if (_dupenv_s(&localAppData, &length, "LOCALAPPDATA") != 0 || localAppData == nullptr)
			return std::string();
		std::string path(localAppData);
		std::free(localAppData);
		path += "\\UT4VoiceRelay";
		CreateDirectoryA(path.c_str(), nullptr);
		path += "\\relay-ticket.bin";
		return path;
	}

	// Encrypts ticket bytes with CurrentUser-scoped DPAPI and writes them to
	// path (default_path() if empty). Any failure leaves an existing file at
	// that path untouched.
	static bool save(const std::vector<std::uint8_t>& ticket, std::string& error, std::string path = std::string()) {
		if (path.empty()) path = default_path();
		if (path.empty()) { error = "could not resolve LOCALAPPDATA"; return false; }
		if (ticket.empty()) { error = "ticket must not be empty"; return false; }
		DATA_BLOB input{};
		input.pbData = const_cast<BYTE*>(ticket.data());
		input.cbData = static_cast<DWORD>(ticket.size());
		DATA_BLOB output{};
		if (!CryptProtectData(&input, L"UT4VoiceRelay ticket", nullptr, nullptr, nullptr,
			CRYPTPROTECT_UI_FORBIDDEN, &output)) {
			error = "CryptProtectData failed";
			return false;
		}
		FILE* file = nullptr;
		bool ok = fopen_s(&file, path.c_str(), "wb") == 0 && file != nullptr;
		if (ok) {
			ok = std::fwrite(output.pbData, 1, output.cbData, file) == output.cbData;
			std::fclose(file);
		}
		if (!ok) error = "failed to write ticket file";
		if (output.pbData) LocalFree(output.pbData);
		return ok;
	}

	// Reads path (default_path() if empty) and decrypts it with CurrentUser-
	// scoped DPAPI. Returns false, with ticket left untouched, if the file is
	// missing, unreadable, or was protected under a different Windows user
	// account; the caller should treat all of those identically to "no
	// ticket cached yet" and fall back to its own non-ticket connect path.
	static bool load(std::vector<std::uint8_t>& ticket, std::string& error, std::string path = std::string()) {
		if (path.empty()) path = default_path();
		if (path.empty()) { error = "could not resolve LOCALAPPDATA"; return false; }
		FILE* file = nullptr;
		if (fopen_s(&file, path.c_str(), "rb") != 0 || file == nullptr) {
			error = "ticket file not found";
			return false;
		}
		std::vector<std::uint8_t> encrypted;
		char buffer[4096];
		std::size_t read = 0;
		while ((read = std::fread(buffer, 1, sizeof(buffer), file)) > 0)
			encrypted.insert(encrypted.end(), buffer, buffer + read);
		std::fclose(file);
		if (encrypted.empty()) { error = "ticket file is empty"; return false; }
		DATA_BLOB input{};
		input.pbData = encrypted.data();
		input.cbData = static_cast<DWORD>(encrypted.size());
		DATA_BLOB output{};
		if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)) {
			error = "CryptUnprotectData failed (wrong user, or file corrupted/tampered)";
			return false;
		}
		ticket.assign(output.pbData, output.pbData + output.cbData);
		if (output.pbData) LocalFree(output.pbData);
		return true;
	}

	// Best-effort removal for re-enrollment/logout; a missing file is not an
	// error.
	static bool clear(std::string path = std::string()) {
		if (path.empty()) path = default_path();
		if (path.empty()) return true;
		return DeleteFileA(path.c_str()) != 0 || GetLastError() == ERROR_FILE_NOT_FOUND;
	}
};

} // namespace voice_relay
