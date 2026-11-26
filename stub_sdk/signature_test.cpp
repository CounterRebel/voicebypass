// Offline PE export-table signature check; opens no DLL and never loads it.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

namespace {
int failures = 0;
void check(bool value, const char* text) {
	std::printf("%s: %s\n", value ? "PASS" : "FAIL", text);
	if (!value) ++failures;
}

bool rva_to_offset(HANDLE file, DWORD file_size, DWORD rva, DWORD& offset) {
	IMAGE_DOS_HEADER dos{};
	DWORD read = 0;
	if (!ReadFile(file, &dos, sizeof(dos), &read, nullptr) || read != sizeof(dos) || dos.e_magic != IMAGE_DOS_SIGNATURE) return false;
	if (SetFilePointer(file, dos.e_lfanew, nullptr, FILE_BEGIN) == INVALID_SET_FILE_POINTER) return false;
	DWORD signature = 0;
	if (!ReadFile(file, &signature, sizeof(signature), &read, nullptr) || read != sizeof(signature) || signature != IMAGE_NT_SIGNATURE) return false;
	IMAGE_FILE_HEADER file_header{};
	if (!ReadFile(file, &file_header, sizeof(file_header), &read, nullptr) || read != sizeof(file_header)) return false;
	WORD size_optional = file_header.SizeOfOptionalHeader;
	std::vector<unsigned char> optional(size_optional);
	if (!ReadFile(file, optional.data(), size_optional, &read, nullptr) || read != size_optional) return false;
	if (file_header.Machine != IMAGE_FILE_MACHINE_AMD64) return false;
	if (size_optional < sizeof(IMAGE_OPTIONAL_HEADER64)) return false;
	const auto& optional64 = *reinterpret_cast<const IMAGE_OPTIONAL_HEADER64*>(optional.data());
	if (optional64.NumberOfRvaAndSizes == 0) return false;
	DWORD section_count = file_header.NumberOfSections;
	std::vector<IMAGE_SECTION_HEADER> sections(section_count);
	if (!ReadFile(file, sections.data(), section_count * sizeof(IMAGE_SECTION_HEADER), &read, nullptr) ||
		read != section_count * sizeof(IMAGE_SECTION_HEADER)) return false;
	for (const auto& section : sections) {
		DWORD start = section.VirtualAddress;
		DWORD end = start + (section.Misc.VirtualSize > section.SizeOfRawData ? section.Misc.VirtualSize : section.SizeOfRawData);
		if (rva >= start && rva < end) {
			offset = section.PointerToRawData + (rva - start);
			return offset < file_size;
		}
	}
	return false;
}
}

int main(int argc, char** argv) {
	if (argc != 2) { std::fprintf(stderr, "Usage: signature_test <vivoxsdk_x64.dll>\n"); return 2; }
	std::wstring path;
	int chars = MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, nullptr, 0);
	if (chars <= 0) return 2;
	path.resize(static_cast<std::size_t>(chars));
	MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, &path[0], chars);
	HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_READONLY, nullptr);
	if (file == INVALID_HANDLE_VALUE) { std::fprintf(stderr, "Cannot open DLL: %lu\n", GetLastError()); return 2; }
	DWORD file_size = GetFileSize(file, nullptr);
	if (file_size == INVALID_FILE_SIZE) { CloseHandle(file); return 2; }

	if (SetFilePointer(file, 0, nullptr, FILE_BEGIN) == INVALID_SET_FILE_POINTER) { CloseHandle(file); return 2; }
	IMAGE_DOS_HEADER dos{};
	DWORD read = 0;
	bool dosOk = ReadFile(file, &dos, sizeof(dos), &read, nullptr) && read == sizeof(dos) && dos.e_magic == IMAGE_DOS_SIGNATURE;
	check(dosOk, "PE DOS header present");
	if (!dosOk) { CloseHandle(file); return 1; }
	if (SetFilePointer(file, dos.e_lfanew, nullptr, FILE_BEGIN) == INVALID_SET_FILE_POINTER) { CloseHandle(file); return 2; }
	DWORD signature = 0;
	check(ReadFile(file, &signature, sizeof(signature), &read, nullptr) && read == sizeof(signature) && signature == IMAGE_NT_SIGNATURE,
		"PE signature present");
	IMAGE_FILE_HEADER file_header{};
	if (!ReadFile(file, &file_header, sizeof(file_header), &read, nullptr) || read != sizeof(file_header)) { CloseHandle(file); return 2; }
	check(file_header.Machine == IMAGE_FILE_MACHINE_AMD64, "PE image is x64");
	std::vector<unsigned char> optional(file_header.SizeOfOptionalHeader);
	if (!ReadFile(file, optional.data(), static_cast<DWORD>(optional.size()), &read, nullptr) || read != optional.size()) { CloseHandle(file); return 2; }
	const auto& optional64 = *reinterpret_cast<const IMAGE_OPTIONAL_HEADER64*>(optional.data());
	DWORD export_rva = optional64.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress;
	DWORD export_size = optional64.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].Size;
	DWORD export_offset = 0;
	std::vector<IMAGE_SECTION_HEADER> sections(file_header.NumberOfSections);
	if (!ReadFile(file, sections.data(), file_header.NumberOfSections * sizeof(IMAGE_SECTION_HEADER), &read, nullptr) ||
		read != file_header.NumberOfSections * sizeof(IMAGE_SECTION_HEADER)) { CloseHandle(file); return 2; }
	bool exportFound = export_rva != 0 && export_size != 0;
	for (const auto& section : sections) {
		DWORD start = section.VirtualAddress;
		DWORD end = start + (section.Misc.VirtualSize > section.SizeOfRawData ? section.Misc.VirtualSize : section.SizeOfRawData);
		if (export_rva >= start && export_rva < end) {
			export_offset = section.PointerToRawData + (export_rva - start);
			exportFound = exportFound && export_offset < file_size;
			break;
		}
	}
	check(exportFound, "export table present");
	if (!exportFound) { CloseHandle(file); return 1; }

	if (SetFilePointer(file, static_cast<LONG>(export_offset), nullptr, FILE_BEGIN) == INVALID_SET_FILE_POINTER) { CloseHandle(file); return 2; }
	IMAGE_EXPORT_DIRECTORY exports{};
	if (!ReadFile(file, &exports, sizeof(exports), &read, nullptr) || read != sizeof(exports)) { CloseHandle(file); return 2; }
	std::set<std::string> names;
	DWORD names_offset = 0;
	bool namesFound = false;
	for (const auto& section : sections) {
		DWORD start = section.VirtualAddress;
		DWORD end = start + (section.Misc.VirtualSize > section.SizeOfRawData ? section.Misc.VirtualSize : section.SizeOfRawData);
		if (exports.AddressOfNames >= start && exports.AddressOfNames < end) {
			names_offset = section.PointerToRawData + (exports.AddressOfNames - start);
			namesFound = true;
			break;
		}
	}
	check(namesFound, "export name table present");
	if (!namesFound) { CloseHandle(file); return 1; }
	if (SetFilePointer(file, static_cast<LONG>(names_offset), nullptr, FILE_BEGIN) == INVALID_SET_FILE_POINTER) { CloseHandle(file); return 2; }
	std::vector<DWORD> rvas(exports.NumberOfNames);
	if (!ReadFile(file, rvas.data(), exports.NumberOfNames * sizeof(DWORD), &read, nullptr) || read != exports.NumberOfNames * sizeof(DWORD)) { CloseHandle(file); return 2; }
	for (DWORD name_rva : rvas) {
		DWORD name_offset = 0;
		bool mapped = false;
		for (const auto& section : sections) {
			DWORD start = section.VirtualAddress;
			DWORD end = start + (section.Misc.VirtualSize > section.SizeOfRawData ? section.Misc.VirtualSize : section.SizeOfRawData);
			if (name_rva >= start && name_rva < end) {
				name_offset = section.PointerToRawData + (name_rva - start);
				mapped = true;
				break;
			}
		}
		if (!mapped) continue;
		if (SetFilePointer(file, static_cast<LONG>(name_offset), nullptr, FILE_BEGIN) == INVALID_SET_FILE_POINTER) continue;
		char name[256]{};
		DWORD length = 0;
		for (; length + 1 < sizeof(name); ++length) {
			char byte = 0;
			if (!ReadFile(file, &byte, 1, &read, nullptr) || read != 1 || byte == '\0') break;
			name[length] = byte;
		}
		if (length) names.insert(name);
	}

	const char* required[] = {
		"vx_req_connector_mute_local_mic_create","vx_req_session_set_participant_mute_for_me_create",
		"vx_req_connector_set_local_mic_volume_create","vx_req_connector_set_local_speaker_volume_create",
		"vx_req_aux_get_render_devices_create","vx_req_aux_get_capture_devices_create",
		"vx_req_aux_set_render_device_create","vx_req_session_set_participant_volume_for_me_create",
		"vx_req_aux_set_capture_device_create","vx_req_connector_mute_local_speaker_create",
		"vx_req_session_text_connect_create","vx_req_session_media_disconnect_create","vx_req_session_media_connect_create",
		"vx_req_sessiongroup_set_tx_no_session_create","vx_req_sessiongroup_set_tx_all_sessions_create",
		"vx_req_sessiongroup_set_tx_session_create","vx_req_sessiongroup_remove_session_create",
		"vx_req_sessiongroup_add_session_create","vx_req_sessiongroup_create_create","vx_req_account_logout_create",
		"vx_req_account_anonymous_login_create","vx_req_connector_initiate_shutdown_create","vx_req_connector_create_create",
		"vx_destroy_message","vx_uninitialize","vx_get_default_config3","vx_initialize3","vx_issue_request3",
		"vx_issue_request","vx_get_message","vx_strdup","vx_get_error_string",
		"vx_req_account_control_communications_create","vx_req_session_text_disconnect_create","vx_req_session_set_local_speaker_volume_create"
	};
	bool allRequired = true;
	for (const char* name : required) {
		if (!names.count(name)) {
			std::fprintf(stderr, "Missing export: %s\n", name);
			allRequired = false;
		}
	}
	check(allRequired, "all 35 plugin imports present");
	check(names.count("vx_stub_enqueue_event") && names.count("vx_stub_relay_connect") &&
		names.count("vx_stub_relay_error") && names.count("vx_stub_relay_close") &&
		names.count("vx_stub_relay_send_audio"), "test-only relay/event controls present");
	CloseHandle(file);
	return failures ? 1 : 0;
}
