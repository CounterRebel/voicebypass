#include "client.h"
#include "server.h"
#include "..\ticket_service\text_util.h"
#include <cstdio>
#include <fstream>

using namespace voice_relay;
namespace p = voice_relay::protocol;

int main() {
	char directory[MAX_PATH]{};
	char temporary[MAX_PATH]{};
	if (!GetTempPathA(MAX_PATH, directory) || !GetTempFileNameA(directory, "vbi", 0, temporary)) return 1;
	if (!DeleteFileA(temporary) || !CreateDirectoryA(temporary, nullptr)) return 1;
	if (_putenv_s("LOCALAPPDATA", temporary) != 0) return 1;
	const std::string path = std::string(temporary) + "\\bans.txt";
	{ std::ofstream file(path); if (!file) return 1; }
	secure::Key transport{}, signing{};
	transport.fill(17);
	signing.fill(39);
	SetEnvironmentVariableA("VIVOX_RELAY_KEY", ticket_service::hex_encode(transport.data(), transport.size()).c_str());
	SetEnvironmentVariableA("VIVOX_TICKET_KEY", ticket_service::hex_encode(signing.data(), signing.size()).c_str());
	SetEnvironmentVariableA("VIVOX_BAN_LIST", path.c_str());
	std::string error;
	int failures = 0;
	auto check = [&](bool ok, const char* text) {
		std::printf("%s: %s\n", ok ? "PASS" : "FAIL", text);
		if (!ok) ++failures;
	};
	Ticket ticket;
	ticket.account_id.fill(5);
	ticket.expires_at_unix = unix_time_now() + 60;
	std::vector<std::uint8_t> bytes;
	if (!issue_ticket(signing, ticket, bytes, error)) return 1;
	{
		std::ofstream file(path);
		file << ticket_service::hex_encode(ticket.account_id.data(), ticket.account_id.size()) << '\n';
	}
	Server server;
	if (!server.start(0, error)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
	Client client;
	if (!client.connect_loopback(server.port(), transport, error)) { std::fprintf(stderr, "connect: %s\n", error.c_str()); return 1; }
	for (int i = 0; i < 2000 && client.state() != Client::State::connected; ++i)
		if (!server.tick(1, error) || !client.tick(1, error)) { std::fprintf(stderr, "handshake: %s\n", error.c_str()); return 1; }
	if (!client.enqueue(Frame{p::auth_ticket, bytes}, error)) { std::fprintf(stderr, "enqueue: %s\n", error.c_str()); return 1; }
	bool closed = false;
	for (int i = 0; i < 2000; ++i) {
		if (!server.tick(1, error)) return 1;
		if (!client.tick(1, error) || client.state() != Client::State::connected) { closed = true; break; }
	}
	check(closed, "banned account connection is closed");
	client.close();
	server.close();
	{ std::ofstream file(path, std::ios::trunc); }
	if (!server.start(0, error) || !client.connect_loopback(server.port(), transport, error)) { std::fprintf(stderr, "restart: %s\n", error.c_str()); return 1; }
	for (int i = 0; i < 2000 && client.state() != Client::State::connected; ++i)
		if (!server.tick(1, error) || !client.tick(1, error)) { std::fprintf(stderr, "second handshake: %s\n", error.c_str()); return 1; }
	if (!client.enqueue(Frame{p::auth_ticket, bytes}, error)) { std::fprintf(stderr, "second enqueue: %s\n", error.c_str()); return 1; }
	Frame response;
	bool accepted = false;
	for (int i = 0; i < 2000; ++i) {
		if (!server.tick(1, error) || !client.tick(1, error)) return 1;
		if (client.pop(response)) {
			accepted = response.type == p::reply && response.payload == std::vector<std::uint8_t>{p::auth_ticket, 0};
			break;
		}
	}
	check(accepted, "unbanned account authenticates after relay restart");
	client.close();
	server.close();
	{ std::ofstream file(path, std::ios::trunc); file << "invalid\n"; }
	check(!server.start(0, error), "relay refuses malformed ban list");
	check(DeleteFileA(path.c_str()) != FALSE, "remove temporary list");
	check(RemoveDirectoryA((std::string(temporary) + "\\UT4VoiceRelay").c_str()) != FALSE, "remove temporary data directory");
	check(RemoveDirectoryA(temporary) != FALSE, "remove temporary test directory");
	return failures ? 1 : 0;
}
