// Round-trip and failure-mode tests for the DPAPI-backed local ticket cache
// (relay/ticket_store.h). Runs against a dedicated temp file, never the real
// %LOCALAPPDATA%\UT4VoiceRelay\relay-ticket.bin path, and cleans it up
// afterward regardless of outcome.
#include "ticket_store.h"
#include <cstdio>
#include <string>
#include <vector>

namespace {
using namespace voice_relay;
int failures = 0;

void check(bool value, const char* text) {
	std::printf("%s: %s\n", value ? "PASS" : "FAIL", text);
	if (!value) ++failures;
}

std::string temp_path() {
	char dir[MAX_PATH]{};
	char file[MAX_PATH]{};
	if (GetTempPathA(MAX_PATH, dir) == 0) return std::string();
	if (GetTempFileNameA(dir, "vbt", 0, file) == 0) return std::string();
	return std::string(file);
}
}

int main() {
	std::string path = temp_path();
	check(!path.empty(), "a temp path is available for the isolated store test");

	std::vector<std::uint8_t> ticket{1, 2, 3, 4, 5, 0xFF, 0x00, 0x80};
	std::string error;
	check(TicketStore::save(ticket, error, path), "saving a ticket to an existing temp file succeeds");

	std::vector<std::uint8_t> loaded;
	check(TicketStore::load(loaded, error, path) && loaded == ticket,
		"loading round-trips the exact bytes that were saved");

	// The on-disk bytes must not be the plaintext ticket: DPAPI protection
	// should actually be applied, not a pass-through.
	FILE* raw = nullptr;
	std::vector<std::uint8_t> on_disk;
	if (fopen_s(&raw, path.c_str(), "rb") == 0 && raw != nullptr) {
		char buffer[4096];
		std::size_t read = 0;
		while ((read = std::fread(buffer, 1, sizeof(buffer), raw)) > 0)
			on_disk.insert(on_disk.end(), buffer, buffer + read);
		std::fclose(raw);
	}
	check(!on_disk.empty() && on_disk != ticket, "the on-disk bytes are encrypted, not the plaintext ticket");

	std::vector<std::uint8_t> overwritten{9, 9, 9};
	check(TicketStore::save(overwritten, error, path) && TicketStore::load(loaded, error, path) && loaded == overwritten,
		"saving again overwrites the previous ticket");

	check(TicketStore::clear(path), "clearing an existing ticket file succeeds");
	std::vector<std::uint8_t> afterClear;
	check(!TicketStore::load(afterClear, error, path) && error == "ticket file not found",
		"loading after clear reports the file is missing");
	check(TicketStore::clear(path), "clearing an already-missing ticket file is still reported as success");

	check(!TicketStore::save({}, error, path) && error == "ticket must not be empty",
		"saving an empty ticket is rejected locally");

	std::string missingPath = path + ".missing";
	check(!TicketStore::load(afterClear, error, missingPath) && error == "ticket file not found",
		"loading a never-created path reports the file is missing");

	// A file that exists but was never produced by CryptProtectData (e.g.
	// corrupted, or copied from a different machine/user) must fail closed,
	// not silently hand back garbage as if it were a valid ticket.
	std::string corruptPath = path + ".corrupt";
	FILE* corrupt = nullptr;
	if (fopen_s(&corrupt, corruptPath.c_str(), "wb") == 0 && corrupt != nullptr) {
		const char garbage[] = "not a dpapi blob";
		std::fwrite(garbage, 1, sizeof(garbage) - 1, corrupt);
		std::fclose(corrupt);
	}
	std::vector<std::uint8_t> fromCorrupt;
	check(!TicketStore::load(fromCorrupt, error, corruptPath), "loading a non-DPAPI file fails instead of returning garbage");
	DeleteFileA(corruptPath.c_str());

	check(!TicketStore::default_path().empty(), "default_path resolves LOCALAPPDATA in this environment");

	DeleteFileA(path.c_str());
	return failures ? 1 : 0;
}
