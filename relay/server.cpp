// Authenticated and encrypted relay server.
#define FD_SETSIZE 512
#include "server.h"
#include <cerrno>
#include <cstdlib>
#include <cstdio>
#include <string>

#pragma comment(lib, "ws2_32.lib")

int main(int argc, char** argv) {
	if (argc > 3) { std::fprintf(stderr, "Usage: relay_server [port; 0 chooses an available port] [bind IPv4; default 127.0.0.1]\n"); return 2; }
	unsigned long port = 0;
	if (argc >= 2) {
		char* end = nullptr;
		errno = 0;
		port = std::strtoul(argv[1], &end, 10);
		if (errno || end == argv[1] || *end != '\0' || port > 65535) {
			std::fprintf(stderr, "Invalid port: %s\n", argv[1]); return 2;
		}
	}
	const char* bindAddress = argc == 3 ? argv[2] : "127.0.0.1";
	voice_relay::Server server;
	std::string error;
	if (!server.start(bindAddress, static_cast<std::uint16_t>(port), error)) {
		std::fprintf(stderr, "relay: %s\n", error.c_str()); return 1;
	}
	std::printf("Encrypted relay listening on %s:%u (PSK authentication required)\n", bindAddress, server.port());
	std::fflush(stdout);
	while (server.tick(1000, error)) {}
	std::fprintf(stderr, "relay: %s\n", error.c_str());
	return 1;
}
