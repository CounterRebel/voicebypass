// Loopback integration test for framing, protocol routing, and malformed streams.
#include "server.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <string>
#include <thread>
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
SOCKET connect_client(std::uint16_t port) {
	SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (s == INVALID_SOCKET) return s;
	sockaddr_in address{};
	address.sin_family = AF_INET;
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	address.sin_port = htons(port);
	DWORD timeout = 2000;
	if (setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout)) == SOCKET_ERROR ||
		connect(s, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR) {
		closesocket(s);
		return INVALID_SOCKET;
	}
	return s;
}
bool send_bytes(SOCKET s, const std::uint8_t* bytes, std::size_t length) {
	while (length) {
		int sent = send(s, reinterpret_cast<const char*>(bytes), static_cast<int>(length), 0);
		if (sent <= 0) return false;
		bytes += sent;
		length -= static_cast<std::size_t>(sent);
	}
	return true;
}
bool send_frame(SOCKET s, const Frame& frame, bool fragmented = false) {
	std::vector<std::uint8_t> bytes;
	if (!encode_frame(frame, bytes)) return false;
	if (fragmented) {
		for (auto byte : bytes) if (!send_bytes(s, &byte, 1)) return false;
		return true;
	}
	return send_bytes(s, bytes.data(), bytes.size());
}
bool read_frame(SOCKET s, Frame& frame) {
	FrameDecoder decoder;
	for (;;) {
		std::uint8_t byte = 0;
		if (recv(s, reinterpret_cast<char*>(&byte), 1, 0) != 1) return false;
		auto result = decoder.push(byte, frame);
		if (result == FrameStatus::complete) return true;
		if (result == FrameStatus::invalid_length) return false;
	}
}
bool join(SOCKET s, const char* name, bool fragmented = true) {
	std::string value(name);
	Frame frame{p::join, std::vector<std::uint8_t>(value.begin(), value.end())};
	Frame reply;
	return send_frame(s, frame, fragmented) && read_frame(s, reply) && reply.type == p::reply &&
		reply.payload == std::vector<std::uint8_t>{p::join, static_cast<std::uint8_t>(p::Status::ok)};
}
bool readable(SOCKET s, long milliseconds) {
	fd_set set;
	FD_ZERO(&set);
	FD_SET(s, &set);
	timeval timeout{milliseconds / 1000, (milliseconds % 1000) * 1000};
	return select(0, &set, nullptr, nullptr, &timeout) > 0;
}

void test_capacity() {
	Server server;
	std::string error;
	if (!server.start(0, error)) { check(false, "capacity test server starts"); return; }
	std::atomic<bool> stop{false};
	bool server_ok = true;
	std::thread worker([&] {
		while (!stop.load()) if (!server.tick(20, error)) { server_ok = false; break; }
	});
	std::vector<SOCKET> clients;
	bool filled = true;
	for (std::size_t i = 0; i < Server::max_connections; ++i) {
		SOCKET s = connect_client(server.port());
		if (s == INVALID_SOCKET) { filled = false; break; }
		clients.push_back(s);
		if (!join(s, "capacity", false)) { filled = false; break; }
	}
	check(filled, "all connection slots accept joined clients");
	if (filled) {
		SOCKET extra = connect_client(server.port());
		char byte;
		check(extra != INVALID_SOCKET && recv(extra, &byte, 1, 0) == 0, "connection beyond capacity is closed");
		if (extra != INVALID_SOCKET) closesocket(extra);
		bool reused = true;
		for (int i = 0; i < 2; ++i) {
			const std::uint8_t invalid[] = {0, 0};
			SOCKET old = clients.back();
			clients.pop_back();
			bool closed = send_bytes(old, invalid, sizeof(invalid)) && recv(old, &byte, 1, 0) == 0;
			closesocket(old);
			if (!closed) { reused = false; break; }
			SOCKET replacement = connect_client(server.port());
			if (replacement == INVALID_SOCKET) { reused = false; break; }
			clients.push_back(replacement);
			if (!join(replacement, "capacity", false)) { reused = false; break; }
		}
		check(reused, "disconnected members and connection slots are released");
	}
	for (SOCKET s : clients) closesocket(s);
	stop = true;
	worker.join();
	if (!server_ok) std::fprintf(stderr, "capacity server tick error: %s\n", error.c_str());
	check(server_ok, "capacity server event loop remained healthy");
}
}

int main() {
	Server server;
	std::string error;
	check(!server.tick(0, error) && !error.empty(), "tick rejects unstarted server");
	if (!server.start(0, error)) { std::fprintf(stderr, "FAIL: start: %s\n", error.c_str()); return 1; }
	check(server.port() != 0, "ephemeral port assigned");
	check(!server.tick(-1, error) && !error.empty(), "negative timeout rejected");
	Server duplicate;
	check(!duplicate.start(server.port(), error) && !error.empty(), "exclusive port binding enforced");
	std::atomic<bool> stop{false};
	bool server_ok = true;
	std::thread worker([&] {
		while (!stop.load()) if (!server.tick(20, error)) { server_ok = false; break; }
	});
	SOCKET a = connect_client(server.port());
	SOCKET b = connect_client(server.port());
	SOCKET c = connect_client(server.port());
	check(a != INVALID_SOCKET && b != INVALID_SOCKET && c != INVALID_SOCKET, "connect three loopback clients");
	if (a != INVALID_SOCKET && b != INVALID_SOCKET && c != INVALID_SOCKET) {
		bool joins = join(a, "red") && join(b, "red") && join(c, "blue");
		check(joins, "fragmented joins receive success replies");
		if (joins) {
			Frame incoming;
			bool routed = send_frame(a, Frame{p::audio, {0, 0xFE, 0xFF}}, true) && read_frame(b, incoming);
			check(routed && incoming.type == p::audio_delivery && incoming.payload.size() == 11 &&
				incoming.payload[8] == 0 && incoming.payload[9] == 0xFE && incoming.payload[10] == 0xFF &&
				!readable(a, 100) && !readable(c, 100), "audio reaches only same-channel peer");
			Frame first, second;
			bool ordered = send_frame(a, Frame{p::audio, {42}}) && send_frame(a, Frame{p::audio, {43}}) &&
				read_frame(b, first) && read_frame(b, second);
			check(ordered && first.type == p::audio_delivery && second.type == p::audio_delivery &&
				first.payload.size() == 9 && second.payload.size() == 9 &&
				first.payload[8] == 42 && second.payload[8] == 43 &&
				std::equal(first.payload.begin(), first.payload.begin() + 8, second.payload.begin()),
				"audio deliveries preserve ordering and sender ID");
			Frame leave{p::leave, {}};
			Frame reply;
			check(send_frame(b, leave) && read_frame(b, reply) && reply.type == p::reply &&
				reply.payload == std::vector<std::uint8_t>{p::leave, 0}, "leave returns success");
			check(read_frame(a, reply) && reply.type == p::sender_departed && reply.payload.size() == 8,
				"remaining channel member receives departure");
			check(send_frame(a, Frame{p::audio, {1}}) && !readable(b, 100), "left client receives no audio");
			const std::uint8_t invalid[] = {0, 0};
			char byte;
			check(send_bytes(c, invalid, sizeof(invalid)) && recv(c, &byte, 1, 0) == 0,
				"malformed frame closes offending connection");
			check(send_frame(a, Frame{p::leave, {}}) && read_frame(a, reply) && reply.type == p::reply &&
				reply.payload == std::vector<std::uint8_t>{p::leave, 0}, "other clients remain responsive");
		}
	}
	if (a != INVALID_SOCKET) closesocket(a);
	if (b != INVALID_SOCKET) closesocket(b);
	if (c != INVALID_SOCKET) closesocket(c);
	stop = true;
	worker.join();
	if (!server_ok) std::fprintf(stderr, "server tick error: %s\n", error.c_str());
	check(server_ok, "server event loop remained healthy");
	server.close();
	test_capacity();
	return failures ? 1 : 0;
}
