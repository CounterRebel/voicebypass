#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
	int argc = 0;
	LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	if (!argv) return 1;
	if (argc > 1) {
		const bool self_test = argc == 2 && lstrcmpW(argv[1], L"--self-test") == 0;
		LocalFree(argv);
		return self_test ? 0 : 2;
	}
	LocalFree(argv);

	MessageBoxW(nullptr,
		L"Development preview only - voice chat is not available.\n\n"
		L"This package does not install, update, launch, or modify UT4; "
		L"it does not import accounts or change an existing Voice Client installation.\n\n"
		L"Safe game integration and recovery on update and uninstall have not been implemented. "
		L"Do not submit or distribute this preview as the finished Store edition.",
		L"UT4 Voice Client - Development Preview", MB_OK | MB_ICONINFORMATION);
	return 0;
}
