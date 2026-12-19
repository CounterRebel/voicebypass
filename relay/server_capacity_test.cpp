#define FD_SETSIZE 512
#include "server.h"
#include <cstdio>
#include <vector>

#pragma comment(lib, "ws2_32.lib")

int main() {
	using namespace voice_relay;
	secure::Key key{};
	key.fill(17);
	Server server;
	std::string error;
	if (!server.start(0, key, error)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
	std::vector<SOCKET> clients;
	bool ok = true;
	for (std::size_t i = 0; i < Server::max_connections + 1; ++i) {
		SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
		if (s == INVALID_SOCKET) { ok = false; break; }
		clients.push_back(s);
		sockaddr_in address{};
		address.sin_family = AF_INET;
		address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		address.sin_port = htons(server.port());
		if (connect(s, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR ||
			!server.tick(100, error)) { ok = false; break; }
	}
	fd_set reads;
	FD_ZERO(&reads);
	if (ok) FD_SET(clients.back(), &reads);
	timeval timeout{1, 0};
	char byte = 0;
	const bool refused = ok && select(0, &reads, nullptr, nullptr, &timeout) > 0 &&
		recv(clients.back(), &byte, 1, 0) == 0;
	const bool capacity = refused && Server::max_connections == 511 && server.connection_count() == 511;
	std::printf("%s: server accepts 511 connections and refuses the 512th\n", capacity ? "PASS" : "FAIL");
	for (SOCKET s : clients) closesocket(s);
	server.close();
	if (!ok) std::fprintf(stderr, "capacity test failed: %s\n", error.c_str());
	return capacity ? 0 : 1;
}
