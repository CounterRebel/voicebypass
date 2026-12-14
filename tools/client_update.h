#pragma once
#include <windows.h>
#include <wincrypt.h>
#include <bcrypt.h>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>
#include "../ticket_service/text_util.h"
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "bcrypt.lib")

namespace client_update {
constexpr const char* publisher_thumbprint = "75124CE39DA8C5ADCA4D2A9A2BB969F418B1B661";
inline const std::vector<std::wstring>& payload_files() {
	static const std::vector<std::wstring> files{L"voice_login.exe", L"version.dll", L"vivoxsdk_x64.dll",
		L"UT4VoiceClient-GUI-Installer.exe", L"Start-UT4Voice.ps1"};
	return files;
}
inline bool read_file(const std::wstring& path, std::vector<BYTE>& bytes) {
	std::ifstream input(path, std::ios::binary | std::ios::ate);
	if (!input || input.tellg() <= 0 || input.tellg() > 64 * 1024 * 1024) return false;
	bytes.resize(static_cast<size_t>(input.tellg()));
	input.seekg(0);
	return static_cast<bool>(input.read(reinterpret_cast<char*>(bytes.data()), bytes.size()));
}
inline std::string hex(const BYTE* data, size_t size) {
	static const char digits[] = "0123456789ABCDEF";
	std::string value;
	for (size_t i = 0; i < size; ++i) {
		value += digits[data[i] >> 4];
		value += digits[data[i] & 15];
	}
	return value;
}
using Payload = std::map<std::wstring, std::vector<BYTE>>;
inline bool verify_package(const std::wstring& directory, std::wstring& error, Payload* snapshot = nullptr) {
	std::vector<BYTE> manifest, signature;
	if (!read_file(directory + L"\\client-release.json", manifest) ||
		!read_file(directory + L"\\client-release.p7s", signature)) {
		error = L"The signed update manifest is missing or unreadable.";
		return false;
	}
	CRYPT_VERIFY_MESSAGE_PARA parameters{};
	parameters.cbSize = sizeof(parameters);
	parameters.dwMsgAndCertEncodingType = X509_ASN_ENCODING | PKCS_7_ASN_ENCODING;
	const BYTE* content = manifest.data();
	DWORD length = static_cast<DWORD>(manifest.size());
	PCCERT_CONTEXT signer = nullptr;
	if (!CryptVerifyDetachedMessageSignature(&parameters, 0, signature.data(), static_cast<DWORD>(signature.size()),
		1, &content, &length, &signer)) {
		error = L"The update manifest signature is invalid.";
		return false;
	}
	BYTE thumbprint[20]{};
	DWORD thumbprint_size = sizeof(thumbprint);
	bool trusted = CertGetCertificateContextProperty(signer, CERT_SHA1_HASH_PROP_ID, thumbprint, &thumbprint_size) &&
		hex(thumbprint, thumbprint_size) == publisher_thumbprint;
	CertFreeCertificateContext(signer);
	if (!trusted) { error = L"The update was not signed by the expected publisher."; return false; }
	std::string json(manifest.begin(), manifest.end());
	for (const auto& file : payload_files()) {
		std::vector<BYTE> bytes;
		std::string expected;
		std::string name;
		for (wchar_t character : file) name.push_back(static_cast<char>(character));
		BYTE hash[32]{};
		DWORD hash_size = sizeof(hash);
		if (!ticket_service::json_string_field(json, name, expected) ||
			!read_file(directory + L"\\" + file, bytes) ||
			!CryptHashCertificate2(BCRYPT_SHA256_ALGORITHM, 0, nullptr, bytes.data(),
				static_cast<DWORD>(bytes.size()), hash, &hash_size) || hex(hash, hash_size) != expected) {
			error = L"The update file is missing or does not match its signed hash: " + file;
			return false;
		}
		if (snapshot) (*snapshot)[file] = std::move(bytes);
	}
	if (snapshot) {
		(*snapshot)[L"client-release.json"] = std::move(manifest);
		(*snapshot)[L"client-release.p7s"] = std::move(signature);
	}
	return true;
}
}
