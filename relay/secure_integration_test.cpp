#include "client.h"
#include "server.h"
#include <cstdio>
#include <string>
#include <vector>

#pragma comment(lib, "ws2_32.lib")

namespace {
using namespace voice_relay;
namespace p = voice_relay::protocol;
int failures = 0;

void check(bool value, const char* text) {
	std::printf("%s: %s\n", value ? "PASS" : "FAIL", text);
	if (!value) ++failures;
}

secure::Key test_key(std::uint8_t offset = 0) {
	secure::Key key{};
	for (std::size_t i = 0; i < key.size(); ++i) key[i] = static_cast<std::uint8_t>(i + offset);
	return key;
}

bool pump(Server& server, Client& first, Client& second, std::string& error) {
	return server.tick(1, error) && first.tick(1, error) && second.tick(1, error);
}

bool wait_connected(Server& server, Client& first, Client& second, std::string& error) {
	for (int i = 0; i < 2000; ++i) {
		if (!pump(server, first, second, error)) return false;
		if (first.state() == Client::State::connected && second.state() == Client::State::connected) return true;
	}
	error = "secure connection timed out";
	return false;
}

bool wait_frame(Server& server, Client& first, Client& second, Client& target, Frame& frame, std::string& error) {
	for (int i = 0; i < 2000; ++i) {
		if (target.pop(frame)) return true;
		if (!pump(server, first, second, error)) return false;
	}
	error = "encrypted frame timed out";
	return false;
}
}

int main() {
	std::string error;
	const secure::Key key = test_key();
	const secure::Key wrong_key = test_key(1);
	Server server;
	if (!server.start(0, key, error)) {
		std::fprintf(stderr, "server start failed: %s\n", error.c_str());
		return 1;
	}

	Client wrong;
	bool wrong_started = wrong.connect_loopback(server.port(), wrong_key, error);
	bool wrong_rejected = false;
	for (int i = 0; wrong_started && i < 2000; ++i) {
		if (!server.tick(1, error)) break;
		if (!wrong.tick(1, error)) { wrong_rejected = true; break; }
	}
	check(wrong_started && wrong_rejected && wrong.state() == Client::State::disconnected,
		"client with the wrong PSK is rejected before becoming connected");

	Client a;
	Client b;
	bool started = a.connect_loopback(server.port(), key, error) && b.connect_loopback(server.port(), key, error);
	bool connected = started && wait_connected(server, a, b, error);
	check(connected, "two clients mutually authenticate with the relay");
	if (connected) {
		Frame join{p::join, {'r', 'e', 'd'}};
		Frame reply_a, reply_b;
		bool joined = a.enqueue(join, error) && b.enqueue(join, error) &&
			wait_frame(server, a, b, a, reply_a, error) &&
			wait_frame(server, a, b, b, reply_b, error);
		check(joined && reply_a.type == p::reply && reply_b.type == p::reply &&
			reply_a.payload == std::vector<std::uint8_t>{p::join, 0} &&
			reply_b.payload == std::vector<std::uint8_t>{p::join, 0},
			"join requests and replies cross the encrypted channel");

		Frame delivered;
		bool routed = joined && a.enqueue(Frame{p::audio, {0, 0xFE, 0xFF}}, error) &&
			wait_frame(server, a, b, b, delivered, error);
		check(routed && delivered.type == p::audio_delivery && delivered.payload.size() == 11 &&
			delivered.payload[8] == 0 && delivered.payload[9] == 0xFE && delivered.payload[10] == 0xFF,
			"binary audio is encrypted, routed, authenticated, and decrypted");
	}

	a.close();
	b.close();
	wrong.close();
	server.close();
	if (failures && !error.empty()) std::fprintf(stderr, "last error: %s\n", error.c_str());
	return failures ? 1 : 0;
}
