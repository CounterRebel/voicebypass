#include "..\relay\server.h"
#include "..\relay\client.h"
#include "..\ticket_service\text_util.h"
#include <windows.h>
#include <dpapi.h>
#include <array>
#include <cstdio>
#include <vector>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "crypt32.lib")

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    const std::string mode = argv[2];
    const bool session = mode == "session";
    const bool disabled = mode == "disabled";
    if (!session && !disabled && mode != "invalid" && mode != "missing") return 2;
    using namespace voice_relay;
    secure::Key transport{}, signing{}, wrong{};
    transport.fill(17); signing.fill(39); wrong.fill(77);
    SetEnvironmentVariableA("VIVOX_RELAY_KEY", ticket_service::hex_encode(transport.data(), transport.size()).c_str());
    SetEnvironmentVariableA("VIVOX_TICKET_KEY", ticket_service::hex_encode(signing.data(), signing.size()).c_str());
    Ticket ticket; ticket.account_id.fill(5); ticket.expires_at_unix = unix_time_now() + 60;
    std::vector<std::uint8_t> bytes; std::string error; Server server;
    if (!issue_ticket(signing, ticket, bytes, error) || !server.start(0, error)) return 1;
    SetEnvironmentVariableA("VIVOX_RELAY_KEY", ticket_service::hex_encode((session ? wrong : transport).data(), transport.size()).c_str());
    const std::string legacyPath = TicketStore::default_path();
    if (legacyPath.empty() || GetFileAttributesA(legacyPath.c_str()) != INVALID_FILE_ATTRIBUTES ||
        !TicketStore::save(bytes, error, legacyPath)) return 1;
    wchar_t cwd[32768]{};
    if (!GetCurrentDirectoryW(static_cast<DWORD>(std::size(cwd)), cwd)) return 1;
    const std::wstring path = std::wstring(cwd) + L"\\sdk-session-integration.bin";
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return 1;
    std::vector<std::uint8_t> plain{'N','C','P','V','O','I','C','E',1};
    plain.insert(plain.end(), bytes.begin(), bytes.end());
    plain.insert(plain.end(), transport.begin(), transport.end());
    DATA_BLOB input{static_cast<DWORD>(plain.size()), plain.data()}, output{};
    if (!CryptProtectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)) return 1;
    SecureZeroMemory(plain.data(), plain.size());
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD written = 0;
    bool ok = file != INVALID_HANDLE_VALUE && WriteFile(file, output.pbData, output.cbData, &written, nullptr) && written == output.cbData;
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    LocalFree(output.pbData);
    if (!ok) { DeleteFileW(path.c_str()); return 1; }
    SetEnvironmentVariableW(L"NCP_CONVERGENCE_MODE", (session || mode == "missing") ? L"session" : disabled ? L"disabled" : L"bad-mode");
    const std::wstring selectedPath = mode == "missing" ? path + L".missing" : path;
    SetEnvironmentVariableW(L"NCP_CONVERGENCE_SESSION_FILE", selectedPath.c_str());
    SetEnvironmentVariableA("VIVOX_RELAY_HOST", "127.0.0.1");
    const std::string port = std::to_string(server.port());
    SetEnvironmentVariableA("VIVOX_RELAY_PORT", port.c_str());
    int chars = MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, nullptr, 0);
    std::wstring dll(static_cast<std::size_t>(chars), L'\0');
    if (chars <= 0 || !MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, dll.data(), chars)) return 1;
    HMODULE library = LoadLibraryExW(dll.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    using Config = int (*)(void*, unsigned int); using Initialize = int (*)(const void*, std::size_t); using Uninitialize = int (*)();
    auto config = library ? reinterpret_cast<Config>(GetProcAddress(library, "vx_get_default_config3")) : nullptr;
    auto initialize = library ? reinterpret_cast<Initialize>(GetProcAddress(library, "vx_initialize3")) : nullptr;
    auto uninitialize = library ? reinterpret_cast<Uninitialize>(GetProcAddress(library, "vx_uninitialize")) : nullptr;
    using RelayConnect = int (*)(unsigned short);
    auto testRelayConnect = library ? reinterpret_cast<RelayConnect>(GetProcAddress(library, "vx_stub_relay_connect")) : nullptr;
    std::array<unsigned char, 0x218> settings{};
    ok = ok && config && initialize && uninitialize && testRelayConnect &&
        config(settings.data(), static_cast<unsigned int>(settings.size())) == 0 && initialize(settings.data(), settings.size()) == 0 &&
        testRelayConnect(server.port()) == -1;
    Client observer;
    Ticket observerTicket = ticket;
    observerTicket.account_id.fill(6);
    std::vector<std::uint8_t> observerBytes;
    if (session) ok = ok && issue_ticket(signing, observerTicket, observerBytes, error) &&
        observer.connect("127.0.0.1", server.port(), transport, error);
    const auto end = GetTickCount64() + (session ? 5000 : 1000);
    bool connected = false, authSent = false, observerAuth = false, queryPending = false, sdkPresent = false;
    std::uint64_t nextQuery = 0;
    while (ok && GetTickCount64() < end) {
        if (!server.tick(5, error)) { ok = false; break; }
        if (!session) { if (server.connection_count()) connected = true; continue; }
        if (!observer.tick(0, error)) { ok = false; break; }
        if (!authSent && observer.state() == Client::State::connected) {
            authSent = observer.enqueue(Frame{protocol::auth_ticket, observerBytes}, error);
            if (!authSent) { ok = false; break; }
        }
        Frame incoming;
        while (observer.pop(incoming)) {
            if (incoming.type == protocol::reply && incoming.payload == std::vector<std::uint8_t>{protocol::auth_ticket, 0}) observerAuth = true;
            if (incoming.type == protocol::presence_result) {
                queryPending = false;
                sdkPresent = incoming.payload == std::vector<std::uint8_t>(ticket.account_id.begin(), ticket.account_id.end());
            }
        }
        if (sdkPresent) break;
        if (observerAuth && !queryPending && GetTickCount64() >= nextQuery) {
            queryPending = observer.enqueue(Frame{protocol::presence_query,
                std::vector<std::uint8_t>(ticket.account_id.begin(), ticket.account_id.end())}, error);
            if (!queryPending) { ok = false; break; }
            nextQuery = GetTickCount64() + 50;
        }
    }
    observer.close();
    ok = ok && (session ? sdkPresent : !connected);
    if (uninitialize) ok = uninitialize() == 0 && ok;
    if (library) FreeLibrary(library);
    server.close();
    ok = DeleteFileW(path.c_str()) != FALSE && ok;
    ok = TicketStore::clear(legacyPath) && ok;
    std::printf("%s: %s SDK initializes and %s relay\n", ok ? "PASS" : "FAIL", mode.c_str(), session ? "uses the session" : "suppresses");
    if (!ok && !error.empty()) std::fprintf(stderr, "%s\n", error.c_str());
    return ok ? 0 : 1;
}
