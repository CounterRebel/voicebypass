#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <appmodel.h>
#include <string>
#include <vector>
#include "store_build_config.h"

namespace {
std::wstring module_directory() {
	std::vector<wchar_t> path(32768);
	DWORD n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
	if (!n || n >= path.size()) return {};
	std::wstring result(path.data(), n);
	auto slash = result.find_last_of(L"\\/");
	return slash == std::wstring::npos ? std::wstring() : result.substr(0, slash);
}
std::wstring quote(const std::wstring& s) { return L"\"" + s + L"\""; }

int fixture(const std::wstring& action, bool gui) {
	const std::wstring root = module_directory();
	if (root.empty() || (action != L"activate" && action != L"restore")) return 1;
	const std::wstring script = root + L"\\transaction\\fixture_cli.py";
	std::wstring cmd = quote(STORE_PYTHON) + L" -I -B " + quote(script) + L" " + action;
	if (action == L"activate") cmd += L" --payload-dir " + quote(root);
	SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
	HANDLE rd = nullptr, wr = nullptr;
	if (!CreatePipe(&rd, &wr, &sa, 0)) return 1;
	if (!SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0)) { CloseHandle(rd); CloseHandle(wr); return 1; }
	STARTUPINFOW si{sizeof(si)};
	si.dwFlags = STARTF_USESTDHANDLES;
	si.hStdOutput = wr; si.hStdError = wr; si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
	PROCESS_INFORMATION pi{};
	std::vector<wchar_t> args(cmd.begin(), cmd.end()); args.push_back(0);
	BOOL started = CreateProcessW(STORE_PYTHON, args.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
								  nullptr, root.c_str(), &si, &pi);
	CloseHandle(wr);
	if (!started) {
		CloseHandle(rd);
		if (gui) MessageBoxW(nullptr, L"Could not start the configured development Python interpreter.", L"Fixture operation failed", MB_OK | MB_ICONERROR);
		return 1;
	}
	CloseHandle(pi.hThread);
	char buf[1024]; DWORD n = 0; std::string output;
	while (ReadFile(rd, buf, sizeof(buf), &n, nullptr) && n) if (output.size() < 8192) output.append(buf, n);
	CloseHandle(rd);
	WaitForSingleObject(pi.hProcess, INFINITE);
	DWORD exit_code = 1; GetExitCodeProcess(pi.hProcess, &exit_code); CloseHandle(pi.hProcess);
	if (gui) {
		int size = MultiByteToWideChar(CP_UTF8, 0, output.data(), static_cast<int>(output.size()), nullptr, 0);
		std::wstring text(size > 0 ? size : 0, L'\0');
		if (size) MultiByteToWideChar(CP_UTF8, 0, output.data(), static_cast<int>(output.size()), text.data(), size);
		if (text.empty()) text = exit_code ? L"Fixture operation failed." : L"Fixture operation completed.";
		MessageBoxW(nullptr, text.c_str(), L"UT4 Voice - fixture operation", MB_OK | (exit_code ? MB_ICONERROR : MB_ICONINFORMATION));
	}
	return exit_code == 0 ? 0 : 1;
}


int account(const std::wstring& action, bool gui) {
 if (action != L"--setup" && action != L"--launch" && action != L"--launch-fail") return 1;
 const std::wstring exe = module_directory() + L"\\fixture_account.exe";
 std::wstring command = quote(exe) + L" " + action;
 std::vector<wchar_t> args(command.begin(), command.end()); args.push_back(0);
 STARTUPINFOW si{sizeof(si)}; PROCESS_INFORMATION pi{};
 if (!CreateProcessW(exe.c_str(), args.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return 1;
 CloseHandle(pi.hThread); WaitForSingleObject(pi.hProcess, INFINITE);
 DWORD result = 1; GetExitCodeProcess(pi.hProcess, &result); CloseHandle(pi.hProcess);
 if (gui) MessageBoxW(nullptr, result == 0 ? L"Synthetic fixture operation succeeded. No real account or game was used." : L"Synthetic fixture operation failed. Initialize the fixture; setup only works once.", L"Fixture account", MB_OK | (result ? MB_ICONERROR : MB_ICONINFORMATION));
 return result == 0 ? 0 : 1;
}

int launch(const std::wstring& game) {
	if (game.size() < 4 || game[1] != L':' || (game[2] != L'\\' && game[2] != L'/') || game.find(L'"') != std::wstring::npos) return 1;
	auto slash = game.find_last_of(L"\\/");
	if (slash == std::wstring::npos || _wcsicmp(game.substr(slash + 1).c_str(), L"UE4-Win64-Shipping.exe") != 0) return 1;
	DWORD attr = GetFileAttributesW(game.c_str());
	if (attr == INVALID_FILE_ATTRIBUTES || (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return 1;
	std::wstring cmd = quote(game) + L" UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal";
	std::vector<wchar_t> args(cmd.begin(), cmd.end()); args.push_back(0);
	STARTUPINFOW si{sizeof(si)}; PROCESS_INFORMATION pi{};
	if (!CreateProcessW(game.c_str(), args.data(), nullptr, nullptr, FALSE, 0, nullptr,
						game.substr(0, slash).c_str(), &si, &pi)) return 1;
	CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
	return 0;
}

void ui() {
	int choice = MessageBoxW(nullptr,
		L"Development build: real account setup and real-game voice activation are BLOCKED. Synthetic fixture account only.\n\n"
		L"Yes: choose and launch UT4 normally, without this build activating voice.\n"
		L"No: open disposable fixture actions.\n"
		L"Cancel: exit.\n\n"
		L"An existing independently installed voice client is not changed by this build.",
		L"UT4 Voice Client - development", MB_YESNOCANCEL | MB_ICONINFORMATION | MB_DEFBUTTON3);
	if (choice == IDYES) {
		wchar_t file[32768]{};
		OPENFILENAMEW dialog{sizeof(dialog)};
		dialog.lpstrFilter = L"UT4 game executable\0UE4-Win64-Shipping.exe\0\0";
		dialog.lpstrFile = file; dialog.nMaxFile = ARRAYSIZE(file);
		dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
		dialog.lpstrTitle = L"Select UE4-Win64-Shipping.exe (launch without activating voice)";
		if (GetOpenFileNameW(&dialog) && launch(file) != 0)
			MessageBoxW(nullptr, L"Could not start the selected UT4 executable.", L"Launch failed", MB_OK | MB_ICONERROR);
	} else if (choice == IDNO) {
		int op = MessageBoxW(nullptr,
            L"Only the configured disposable fixture can be modified. No real account or game is used.\n\n"
            L"Yes: synthetic account setup or launch.\nNo: activate or restore fixture DLLs.\nCancel: exit.",
            L"Fixture only", MB_YESNOCANCEL | MB_ICONWARNING | MB_DEFBUTTON3);
        if (op == IDYES) {
            int step = MessageBoxW(nullptr, L"Yes: create synthetic account (only once).\nNo: refresh and launch the synthetic child.\nCancel: exit.", L"Synthetic account", MB_YESNOCANCEL | MB_ICONINFORMATION | MB_DEFBUTTON3);
            if (step == IDYES) account(L"--setup", true);
            else if (step == IDNO) account(L"--launch", true);
        } else if (op == IDNO) {
            int step = MessageBoxW(nullptr, L"Yes: activate fixture DLLs.\nNo: restore fixture from its independent vault.\nCancel: exit.\n\nRecovery is not automatic on MSIX uninstall; keep the external checkout recovery tool and vault.", L"Fixture recovery", MB_YESNOCANCEL | MB_ICONWARNING | MB_DEFBUTTON3);
            if (step == IDYES) fixture(L"activate", true);
            else if (step == IDNO) fixture(L"restore", true);
        }
	}
}
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
	int argc = 0; LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	if (!argv) return 1;
	int result = 1;
	if (argc == 1) {
        UINT32 length = 0;
        if (GetCurrentApplicationUserModelId(&length, nullptr) == ERROR_INSUFFICIENT_BUFFER && length > 1 && length < 1024) {
            std::vector<wchar_t> id(length);
            if (GetCurrentApplicationUserModelId(&length, id.data()) == ERROR_SUCCESS) {
                std::wstring name(id.data());
                auto split = name.find_last_of(L'!');
                if (split != std::wstring::npos && name.substr(split + 1) == L"FixtureSetup") result = account(L"--setup", false);
                else if (split != std::wstring::npos && name.substr(split + 1) == L"FixtureLaunch") result = account(L"--launch", false);
                else { ui(); result = 0; }
            }
        } else { ui(); result = 0; }
    }
	else if (argc == 2 && lstrcmpW(argv[1], L"--fixture-activate") == 0) result = fixture(L"activate", false);
	else if (argc == 2 && lstrcmpW(argv[1], L"--fixture-restore") == 0) result = fixture(L"restore", false);
	else if (argc == 2 && lstrcmpW(argv[1], L"--fixture-account-setup") == 0) result = account(L"--setup", false);
	else if (argc == 2 && lstrcmpW(argv[1], L"--fixture-account-launch") == 0) result = account(L"--launch", false);
	else if (argc == 2 && lstrcmpW(argv[1], L"--fixture-account-launch-fail") == 0) result = account(L"--launch-fail", false);
	else if (argc == 3 && lstrcmpW(argv[1], L"--launch-unmodified") == 0) result = launch(argv[2]);
	LocalFree(argv); return result;
}
