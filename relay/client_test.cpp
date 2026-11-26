// Real loopback integration checks for the experimental relay client.
#include "client.h"
#include "server.h"
#include <algorithm>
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

bool pump(Server& server, Client& a, Client& b, std::string& error) {
	return server.tick(1, error) && a.tick(1, error) && b.tick(1, error);
}
bool connect_both(Server& server, Client& a, Client& b, std::string& error) {
	if (!a.connect_loopback(server.port(), error) || !b.connect_loopback(server.port(), error)) return false;
	for (int i = 0; i < 1000; ++i) {
		if (!pump(server, a, b, error)) return false;
		if (a.state() == Client::State::connected && b.state() == Client::State::connected) return true;
	}
	error = "connection timed out";
	return false;
}
bool get_frame(Server& server, Client& a, Client& b, Client& target, Frame& frame, std::string& error) {
	for (int i = 0; i < 1000; ++i) {
		if (target.pop(frame)) return true;
		if (!pump(server, a, b, error)) return false;
	}
	error = "frame timed out";
	return false;
}
bool reply_is(const Frame& f, std::uint8_t command, p::Status status) {
	return f.type == p::reply && f.payload == std::vector<std::uint8_t>{command, static_cast<std::uint8_t>(status)};
}

bool send_all(SOCKET socket_handle, const std::vector<std::uint8_t>& bytes) {
	std::size_t offset = 0;
	while (offset < bytes.size()) {
		int sent = send(socket_handle, reinterpret_cast<const char*>(bytes.data() + offset),
			static_cast<int>(bytes.size() - offset), 0);
		if (sent <= 0) return false;
		offset += static_cast<std::size_t>(sent);
	}
	return true;
}

void test_bad_peer() {
	WSADATA data{};
	if (WSAStartup(MAKEWORD(2, 2), &data) != 0) { check(false, "mock peer Winsock startup"); return; }
	SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	sockaddr_in address{};
	address.sin_family = AF_INET;
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	int length = sizeof(address);
	bool listening = listener != INVALID_SOCKET &&
		bind(listener, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != SOCKET_ERROR &&
		listen(listener, 1) != SOCKET_ERROR &&
		getsockname(listener, reinterpret_cast<sockaddr*>(&address), &length) != SOCKET_ERROR;
	check(listening, "mock loopback peer listens");
	Client client;
	std::string error;
	SOCKET peer = INVALID_SOCKET;
	if (listening && client.connect_loopback(ntohs(address.sin_port), error)) {
		peer = accept(listener, nullptr, nullptr);
		for (int i = 0; i < 1000 && client.state() == Client::State::connecting; ++i)
			if (!client.tick(2, error)) break;
	}
	bool connected = peer != INVALID_SOCKET && client.state() == Client::State::connected;
	check(connected, "client connects to mock peer");
	if (connected) {
		Frame output{99, {99}};
		bool partial = send_all(peer, {0, 3}) && client.tick(20, error) && !client.pop(output);
		bool complete = send_all(peer, {0x80, 1, 0});
		for (int i = 0; complete && i < 1000; ++i) {
			if (!client.tick(2, error)) { complete = false; break; }
			if (client.pop(output)) break;
		}
		check(partial && complete && reply_is(output, p::join, p::Status::ok), "fragmented incoming frame decoded once complete");
		bool sent = send_all(peer, {0, 0});
		bool rejected = false;
		for (int i = 0; sent && i < 1000; ++i) {
			if (!client.tick(2, error)) { rejected = true; break; }
		}
		check(rejected && error == "invalid frame length from relay" && client.state() == Client::State::disconnected,
			"malformed relay input closes client with explicit error");
	}
	if (peer != INVALID_SOCKET) { closesocket(peer); peer = INVALID_SOCKET; }
	if (listening && client.state() == Client::State::disconnected && client.connect_loopback(ntohs(address.sin_port), error)) {
		peer = accept(listener, nullptr, nullptr);
		for (int i = 0; i < 1000 && client.state() == Client::State::connecting; ++i)
			if (!client.tick(2, error)) break;
	}
	bool reconnected = peer != INVALID_SOCKET && client.state() == Client::State::connected;
	check(reconnected, "client reconnects after malformed input");
	if (reconnected) {
		std::vector<std::uint8_t> batch, encoded;
		encode_frame(Frame{0x81, std::vector<std::uint8_t>(1200)}, encoded);
		for (int i = 0; i < 27; ++i) batch.insert(batch.end(), encoded.begin(), encoded.end());
		encode_frame(Frame{0x81, std::vector<std::uint8_t>(284)}, encoded);
		batch.insert(batch.end(), encoded.begin(), encoded.end());
		bool accepted = batch.size() == Client::max_received_bytes && send_all(peer, batch);
		for (int i = 0; accepted && i < 30; ++i) accepted = client.tick(2, error);
		check(accepted && client.state() == Client::State::connected, "input queue accepts exact byte limit");
		Frame popped;
		bool freed = accepted && client.pop(popped) && popped.type == 0x81 && popped.payload.size() == 1200;
		encode_frame(Frame{0x81, std::vector<std::uint8_t>(1200)}, encoded);
		freed = freed && send_all(peer, encoded);
		for (int i = 0; freed && i < 30; ++i) freed = client.tick(2, error);
		check(freed, "popping a frame releases input queue capacity");
		bool sent = freed && send_all(peer, {0, 1, 0x81});
		bool rejected = false;
		for (int i = 0; sent && i < 1000; ++i) {
			if (!client.tick(2, error)) { rejected = true; break; }
		}
		check(rejected && error == "client input queue is full" && client.state() == Client::State::disconnected,
			"input queue overflow closes client with explicit error");
	}
	if (peer != INVALID_SOCKET) closesocket(peer);
	if (listener != INVALID_SOCKET) closesocket(listener);
	client.close();
	if (WSACleanup() == SOCKET_ERROR) check(false, "mock peer Winsock cleanup");
}
}

int main() {
	Server server;
	Client a, b;
	std::string error;
	check(!a.connect_loopback(0, error) && !error.empty(), "zero port rejected");
	check(!a.enqueue(Frame{p::leave, {}}, error) && !error.empty(), "enqueue while disconnected rejected");
	if (!server.start(0, error)) { std::fprintf(stderr, "server start: %s\n", error.c_str()); return 1; }
	bool connected = connect_both(server, a, b, error);
	check(connected, "two nonblocking clients connect to loopback server");
	if (connected) {
		check(!a.connect_loopback(server.port(), error) && !error.empty(), "duplicate connect rejected");
		check(!a.tick(-1, error) && a.state() == Client::State::connected, "invalid timeout preserves connection");
		Frame join{p::join, {'r', 'e', 'd'}};
		Frame reply_a, reply_b;
		bool joined = a.enqueue(join, error) && b.enqueue(join, error) &&
			get_frame(server, a, b, a, reply_a, error) && get_frame(server, a, b, b, reply_b, error);
		check(joined && reply_is(reply_a, p::join, p::Status::ok) && reply_is(reply_b, p::join, p::Status::ok),
			"join replies delivered to both clients");
		Frame audio1{p::audio, {0, 0xFE, 0xFF}}, audio2{p::audio, {42}};
		Frame first, second;
		bool routed = joined && a.enqueue(audio1, error) && a.enqueue(audio2, error) &&
			get_frame(server, a, b, b, first, error) && get_frame(server, a, b, b, second, error);
		check(routed && first.type == p::audio_delivery && second.type == p::audio_delivery &&
			first.payload.size() == 11 && second.payload.size() == 9 &&
			std::equal(first.payload.begin(), first.payload.begin() + 8, second.payload.begin()) &&
			first.payload[8] == 0 && first.payload[9] == 0xFE && first.payload[10] == 0xFF && second.payload[8] == 42,
			"binary audio and sender ID arrive in order");
		Frame unchanged{77, {88}};
		check(!a.pop(unchanged) && unchanged.type == 77 && unchanged.payload == std::vector<std::uint8_t>{88},
			"empty receive queue preserves output");
		Frame large{0, std::vector<std::uint8_t>(1201)};
		check(!a.enqueue(large, error) && !error.empty(), "oversized frame rejected");
		bool filled = true;
		for (int i = 0; i < 27; ++i) filled = a.enqueue(Frame{0, std::vector<std::uint8_t>(1200)}, error) && filled;
		filled = a.enqueue(Frame{0, std::vector<std::uint8_t>(284)}, error) && filled;
		check(filled && !a.enqueue(Frame{0, {}}, error) && !error.empty(), "output queue enforces exact byte limit");
		a.close();
		check(a.state() == Client::State::disconnected && !a.pop(unchanged), "close resets client state");
	}
	b.close();
	server.close();

	Server peer;
	if (!peer.start(0, error)) { std::fprintf(stderr, "peer start: %s\n", error.c_str()); return 1; }
	Client d;
	bool reconnected = connect_both(peer, a, d, error);
	check(reconnected, "closed client reconnects to restarted server");
	if (reconnected) {
		Frame reply;
		bool joined = a.enqueue(Frame{p::join, {'n', 'e', 'w'}}, error) && get_frame(peer, a, d, a, reply, error);
		check(joined && reply_is(reply, p::join, p::Status::ok), "reconnected client has no stale queued frames");
		peer.close();
		bool disconnected = false;
		for (int i = 0; i < 1000; ++i) {
			if (!a.tick(2, error)) { disconnected = true; break; }
		}
		check(disconnected && a.state() == Client::State::disconnected && !error.empty(), "server shutdown reported and closes client");
	}
	d.close();
	test_bad_peer();
	if (failures && !error.empty()) std::fprintf(stderr, "last error: %s\n", error.c_str());
	return failures ? 1 : 0;
}
