// One-off diagnostic tool: parses a Windows minidump (.dmp) produced by UE4's
// crash reporter and prints the module list, exception record, and a raw
// stack scan of candidate return addresses. This is read-only analysis of an
// already-captured crash dump; it does not run, inject into, or modify UT4.
//
// Build (x64 MSVC developer command prompt):
//   cl /nologo /W4 /EHsc /std:c++17 tools\dump_inspect.cpp /Fe:tools\dump_inspect.exe
// Usage:
//   tools\dump_inspect.exe <path-to-dump.dmp>
#include <Windows.h>
#include <DbgHelp.h>
#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>
#include <algorithm>

namespace {

struct MappedFile {
	HANDLE file = INVALID_HANDLE_VALUE;
	HANDLE mapping = nullptr;
	const std::uint8_t* data = nullptr;
	std::uint64_t size = 0;

	~MappedFile() {
		if (data) UnmapViewOfFile(data);
		if (mapping) CloseHandle(mapping);
		if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
	}
};

bool map_file(const char* path, MappedFile& out) {
	out.file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (out.file == INVALID_HANDLE_VALUE) { std::fprintf(stderr, "CreateFile failed: %lu\n", GetLastError()); return false; }
	LARGE_INTEGER size{};
	if (!GetFileSizeEx(out.file, &size)) { std::fprintf(stderr, "GetFileSizeEx failed: %lu\n", GetLastError()); return false; }
	out.size = static_cast<std::uint64_t>(size.QuadPart);
	out.mapping = CreateFileMappingA(out.file, nullptr, PAGE_READONLY, 0, 0, nullptr);
	if (!out.mapping) { std::fprintf(stderr, "CreateFileMapping failed: %lu\n", GetLastError()); return false; }
	out.data = static_cast<const std::uint8_t*>(MapViewOfFile(out.mapping, FILE_MAP_READ, 0, 0, 0));
	if (!out.data) { std::fprintf(stderr, "MapViewOfFile failed: %lu\n", GetLastError()); return false; }
	return true;
}

std::wstring read_minidump_string(const std::uint8_t* base, RVA rva) {
	if (rva == 0) return L"";
	const auto* str = reinterpret_cast<const MINIDUMP_STRING*>(base + rva);
	return std::wstring(str->Buffer, str->Buffer + (str->Length / sizeof(WCHAR)));
}

struct ModuleInfo {
	std::wstring name;
	std::uint64_t base = 0;
	std::uint32_t size = 0;
};

const ModuleInfo* find_module(const std::vector<ModuleInfo>& modules, std::uint64_t address) {
	for (const auto& m : modules) {
		if (address >= m.base && address < m.base + m.size) return &m;
	}
	return nullptr;
}

std::string narrow(const std::wstring& wide) {
	std::string out;
	out.reserve(wide.size());
	for (wchar_t c : wide) out.push_back(c < 128 ? static_cast<char>(c) : '?');
	return out;
}

}

int main(int argc, char** argv) {
	if (argc != 2) { std::fprintf(stderr, "usage: dump_inspect <path-to-dump.dmp>\n"); return 1; }
	MappedFile mf;
	if (!map_file(argv[1], mf)) return 1;

	const auto* header = reinterpret_cast<const MINIDUMP_HEADER*>(mf.data);
	if (header->Signature != MINIDUMP_SIGNATURE) { std::fprintf(stderr, "not a minidump (bad signature)\n"); return 1; }
	std::printf("Minidump: %s\n", argv[1]);
	std::printf("Streams: %u\n\n", header->NumberOfStreams);

	const auto* directory = reinterpret_cast<const MINIDUMP_DIRECTORY*>(mf.data + header->StreamDirectoryRva);
	std::vector<ModuleInfo> modules;
	const MINIDUMP_EXCEPTION_STREAM* exception_stream = nullptr;
	const MINIDUMP_THREAD_LIST* thread_list = nullptr;
	const MINIDUMP_MEMORY_LIST* memory_list = nullptr;
	const MINIDUMP_MEMORY64_LIST* memory64_list = nullptr;
	const std::uint8_t* memory64_base_data = nullptr;

	for (ULONG32 i = 0; i < header->NumberOfStreams; ++i) {
		const MINIDUMP_DIRECTORY& entry = directory[i];
		const std::uint8_t* stream = mf.data + entry.Location.Rva;
		switch (entry.StreamType) {
		case ModuleListStream: {
			const auto* list = reinterpret_cast<const MINIDUMP_MODULE_LIST*>(stream);
			for (ULONG32 m = 0; m < list->NumberOfModules; ++m) {
				const MINIDUMP_MODULE& mod = list->Modules[m];
				ModuleInfo info;
				info.name = read_minidump_string(mf.data, mod.ModuleNameRva);
				info.base = mod.BaseOfImage;
				info.size = mod.SizeOfImage;
				modules.push_back(std::move(info));
			}
			break;
		}
		case ExceptionStream:
			exception_stream = reinterpret_cast<const MINIDUMP_EXCEPTION_STREAM*>(stream);
			break;
		case ThreadListStream:
			thread_list = reinterpret_cast<const MINIDUMP_THREAD_LIST*>(stream);
			break;
		case MemoryListStream:
			memory_list = reinterpret_cast<const MINIDUMP_MEMORY_LIST*>(stream);
			break;
		case Memory64ListStream:
			memory64_list = reinterpret_cast<const MINIDUMP_MEMORY64_LIST*>(stream);
			memory64_base_data = mf.data + entry.Location.Rva + sizeof(ULONG64) + sizeof(ULONG64);
			break;
		default:
			break;
		}
	}

	std::sort(modules.begin(), modules.end(), [](const ModuleInfo& a, const ModuleInfo& b) { return a.base < b.base; });
	std::printf("=== Modules (%zu) ===\n", modules.size());
	for (const auto& m : modules) {
		std::printf("  base=0x%016llX size=0x%08X (%u bytes) end=0x%016llX  %s\n",
			static_cast<unsigned long long>(m.base), m.size, m.size,
			static_cast<unsigned long long>(m.base + m.size), narrow(m.name).c_str());
	}
	std::printf("\n");

	if (exception_stream) {
		std::uint64_t address = exception_stream->ExceptionRecord.ExceptionAddress;
		std::uint32_t code = exception_stream->ExceptionRecord.ExceptionCode;
		std::printf("=== Exception ===\n");
		std::printf("  ThreadId: %lu\n", exception_stream->ThreadId);
		std::printf("  ExceptionCode: 0x%08X\n", code);
		std::printf("  ExceptionAddress: 0x%016llX\n", static_cast<unsigned long long>(address));
		if (exception_stream->ExceptionRecord.NumberParameters >= 2) {
			std::printf("  ExceptionInformation[0] (0=read,1=write): %llu\n",
				static_cast<unsigned long long>(exception_stream->ExceptionRecord.ExceptionInformation[0]));
			std::printf("  ExceptionInformation[1] (faulting address): 0x%016llX\n",
				static_cast<unsigned long long>(exception_stream->ExceptionRecord.ExceptionInformation[1]));
		}
		const ModuleInfo* mod = find_module(modules, address);
		if (mod) {
			std::printf("  Faulting module: %s\n", narrow(mod->name).c_str());
			std::printf("  Faulting RVA: 0x%08llX (module base 0x%016llX, module size 0x%X)\n",
				static_cast<unsigned long long>(address - mod->base), static_cast<unsigned long long>(mod->base), mod->size);
		} else {
			std::printf("  Faulting module: <not found in module list>\n");
		}

		// Prefer the exception stream's own ThreadContext: it is the precise context
		// captured at the moment of the exception, unlike the generic thread list entry
		// (which may reflect a later point, e.g. inside exception-dispatch machinery).
		{
			bool have_context = exception_stream->ThreadContext.Rva != 0;
			const CONTEXT* context = nullptr;
			if (have_context) {
				context = reinterpret_cast<const CONTEXT*>(mf.data + exception_stream->ThreadContext.Rva);
				std::printf("  (context source: exception stream ThreadContext)\n");
			} else if (thread_list) {
				for (ULONG32 t = 0; t < thread_list->NumberOfThreads; ++t) {
					if (thread_list->Threads[t].ThreadId == exception_stream->ThreadId) {
						context = reinterpret_cast<const CONTEXT*>(mf.data + thread_list->Threads[t].ThreadContext.Rva);
						std::printf("  (context source: thread list, exception stream had no context)\n");
						break;
					}
				}
			}
			if (!context) { std::printf("  (no thread context available)\n"); return 0; }
				std::printf("  RIP=0x%016llX RSP=0x%016llX RBP=0x%016llX\n",
					static_cast<unsigned long long>(context->Rip),
					static_cast<unsigned long long>(context->Rsp),
					static_cast<unsigned long long>(context->Rbp));
				std::printf("  RCX=0x%016llX RDX=0x%016llX R8=0x%016llX R9=0x%016llX\n",
					static_cast<unsigned long long>(context->Rcx), static_cast<unsigned long long>(context->Rdx),
					static_cast<unsigned long long>(context->R8), static_cast<unsigned long long>(context->R9));

				// Heuristic stack scan: find the memory region covering RSP, then look for
				// 8-byte-aligned values that fall inside any loaded module's address range.
				// This is not a verified call stack (no unwind info is used), only a list of
				// plausible return-address candidates, ordered by stack position.
				std::uint64_t region_base = 0, region_size = 0;
				const std::uint8_t* region_data = nullptr;
				if (memory64_list) {
					std::uint64_t running = 0;
					for (ULONG64 d = 0; d < memory64_list->NumberOfMemoryRanges; ++d) {
						const MINIDUMP_MEMORY_DESCRIPTOR64& desc = memory64_list->MemoryRanges[d];
						if (context->Rsp >= desc.StartOfMemoryRange && context->Rsp < desc.StartOfMemoryRange + desc.DataSize) {
							region_base = desc.StartOfMemoryRange;
							region_size = desc.DataSize;
							region_data = memory64_base_data + running;
							break;
						}
						running += desc.DataSize;
					}
				}
				if (!region_data && memory_list) {
					for (ULONG32 d = 0; d < memory_list->NumberOfMemoryRanges; ++d) {
						const MINIDUMP_MEMORY_DESCRIPTOR& desc = memory_list->MemoryRanges[d];
						if (context->Rsp >= desc.StartOfMemoryRange && context->Rsp < desc.StartOfMemoryRange + desc.Memory.DataSize) {
							region_base = desc.StartOfMemoryRange;
							region_size = desc.Memory.DataSize;
							region_data = mf.data + desc.Memory.Rva;
							break;
						}
					}
				}
				if (region_data) {
					std::printf("\n=== Stack scan from RSP (region base=0x%016llX size=0x%llX) ===\n",
						static_cast<unsigned long long>(region_base), static_cast<unsigned long long>(region_size));
					std::uint64_t offset = context->Rsp - region_base;
					int printed = 0;
					for (std::uint64_t i = offset; i + 8 <= region_size && printed < 60; i += 8) {
						std::uint64_t value;
						std::memcpy(&value, region_data + i, sizeof(value));
						const ModuleInfo* candidate = find_module(modules, value);
						if (candidate) {
							std::printf("  [rsp+0x%04llX] 0x%016llX  %s + 0x%llX\n",
								static_cast<unsigned long long>(i - offset), static_cast<unsigned long long>(value),
								narrow(candidate->name).c_str(), static_cast<unsigned long long>(value - candidate->base));
							++printed;
						}
					}
				} else {
					std::printf("  (could not locate memory region covering RSP)\n");
				}
			}
	} else {
		std::printf("No exception stream found.\n");
	}

	return 0;
}
