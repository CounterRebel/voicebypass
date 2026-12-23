#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
	const std::wstring args = GetCommandLineW();
	HANDLE f = CreateFileW(L"fixture-launch.txt", GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (f == INVALID_HANDLE_VALUE) return 1;
	DWORD written = 0;
	BOOL ok = WriteFile(f, args.data(), static_cast<DWORD>(args.size() * sizeof(wchar_t)), &written, nullptr);
	CloseHandle(f);
	return ok && written == args.size() * sizeof(wchar_t) ? 0 : 1;
}
