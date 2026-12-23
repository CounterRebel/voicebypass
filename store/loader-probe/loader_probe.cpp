#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <string>

using FixtureValue = int (*)();

int wmain(int argc, wchar_t** argv) {
	if (argc != 4) {
		std::fwprintf(stderr, L"Expected two absolute DLL paths and an absolute or basename mode.\n");
		return 2;
	}
	const std::wstring mode(argv[3]);
	if (mode != L"absolute" && mode != L"basename") return 2;
	HMODULE first = LoadLibraryW(argv[1]);
	if (!first) {
		std::fwprintf(stderr, L"First load failed: %lu\n", GetLastError());
		return 3;
	}
	auto first_value = reinterpret_cast<FixtureValue>(GetProcAddress(first, "fixture_value"));
	if (!first_value || first_value() != 1) {
		std::fwprintf(stderr, L"Preloaded fixture did not return 1.\n");
		FreeLibrary(first);
		return 4;
	}
	const wchar_t* requested = mode == L"absolute" ? argv[2] : L"fixture_loader_test.dll";
	HMODULE second = LoadLibraryW(requested);
	if (!second) {
		std::fwprintf(stderr, L"Second load failed: %lu\n", GetLastError());
		FreeLibrary(first);
		return 5;
	}
	auto second_value = reinterpret_cast<FixtureValue>(GetProcAddress(second, "fixture_value"));
	wchar_t loaded[32768]{};
	DWORD size = GetModuleFileNameW(second, loaded, static_cast<DWORD>(sizeof(loaded) / sizeof(loaded[0])));
	if (!second_value || size == 0 || size >= sizeof(loaded) / sizeof(loaded[0])) {
		std::fwprintf(stderr, L"Could not inspect loaded fixture module.\n");
		FreeLibrary(second);
		FreeLibrary(first);
		return 6;
	}
	int value = second_value();
	std::wprintf(L"mode=%ls\npreloaded_value=1\nrequested_value=%d\nsame_module=%ls\nloaded_path=%ls\n",
				 mode.c_str(), value, second == first ? L"yes" : L"no", loaded);
	FreeLibrary(second);
	FreeLibrary(first);
	return value == 1 || value == 2 ? 0 : 7;
}
