// Shared SHA-256 guard for offline probes against one observed Vivox SDK build.
#pragma once

#include <windows.h>
#include <bcrypt.h>
#include <array>
#include <vector>
#pragma comment(lib, "bcrypt.lib")

namespace sdk_probe {
// Reads from the current file position to EOF; callers open the file at offset zero
// and keep it open without write sharing until the loaded DLL is released.
inline bool fingerprint(HANDLE file) {
	constexpr std::array<unsigned char, 32> expectedHash = {
		0xE9, 0x92, 0x20, 0x05, 0xBC, 0x60, 0x49, 0x65,
		0xCE, 0x57, 0x8F, 0xE7, 0x63, 0x06, 0x6C, 0xCD,
		0x67, 0x34, 0x9A, 0xA3, 0x08, 0x53, 0x24, 0xD3,
		0xF0, 0x60, 0xE7, 0x8E, 0x34, 0x3B, 0x32, 0x28
	};
	BCRYPT_ALG_HANDLE algorithm = nullptr;
	BCRYPT_HASH_HANDLE hash = nullptr;
	DWORD objectSize = 0, returned = 0;
	std::array<unsigned char, 32> digest{};
	bool ok = false;
	if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return false;
	if (BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objectSize),
			sizeof(objectSize), &returned, 0) >= 0) {
		std::vector<unsigned char> storage(objectSize);
		if (BCryptCreateHash(algorithm, &hash, storage.data(), objectSize, nullptr, 0, 0) >= 0) {
			std::array<unsigned char, 65536> buffer;
			DWORD count = 0;
			ok = true;
			do {
				if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &count, nullptr) ||
					(count && BCryptHashData(hash, buffer.data(), count, 0) < 0)) {
					ok = false;
					break;
				}
			} while (count);
			if (ok) ok = BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) >= 0 && digest == expectedHash;
			BCryptDestroyHash(hash);
		}
	}
	BCryptCloseAlgorithmProvider(algorithm, 0);
	return ok;
}
}
