#include "persistent_session.h"
#include "server.h"
#include "..\ticket_service\text_util.h"
#include <cstdio>

#pragma comment(lib, "ws2_32.lib")

int main() {
	using namespace voice_relay;
	secure::Key transport{}, signing{};
	transport.fill(17);
	signing.fill(39);
	SetEnvironmentVariableA("VIVOX_RELAY_KEY", ticket_service::hex_encode(transport.data(), transport.size()).c_str());
	SetEnvironmentVariableA("VIVOX_TICKET_KEY", ticket_service::hex_encode(signing.data(), signing.size()).c_str());
	Ticket ticket;
	ticket.account_id.fill(5);
	ticket.expires_at_unix = unix_time_now() + 60;
	std::vector<std::uint8_t> bytes;
	std::string error;
	Server server;
	if (!issue_ticket(signing, ticket, bytes, error) || !server.start(0, error)) {
		std::fprintf(stderr, "test setup failed: %s\n", error.c_str());
		return 1;
	}
	PersistentSession client;
	if (!client.start("127.0.0.1", server.port(), bytes, GetTickCount64(), error)) return 1;
	int failures = 0;
	auto check = [&](bool ok, const char* text) {
		std::printf("%s: %s\n", ok ? "PASS" : "FAIL", text);
		if (!ok) ++failures;
	};
	auto wait = [&](auto condition) {
		std::vector<SessionEvent> events;
		for (int i = 0; i < 3000; ++i) {
			if (!server.tick(1, error)) return false;
			if (!client.tick(GetTickCount64(), 1, events, error)) return false;
			if (condition()) return true;
		}
		return false;
	};
	bool ok = wait([&] { return client.account_authenticated(); });
	check(ok && client.channel().empty(), "account authenticates in the menu without audio");
	ok = ok && client.set_room("match", error) && wait([&] { return client.in_desired_room(); });
	check(ok, "match entry joins audio on the authenticated session");
	ok = ok && client.set_room("", error) && wait([&] { return client.channel().empty() && !client.session().command_pending(); });
	check(ok && client.account_authenticated() && !client.session().send_audio({1}, error),
		"match exit retains authentication but disables audio");
	ok = ok && client.set_room("other-match", error) && wait([&] { return client.in_desired_room(); });
	check(ok, "a later match uses the same authenticated session");
	const auto port = server.port();
	server.close();
	std::vector<SessionEvent> disconnect_events;
	bool disconnected = false;
	for (int i = 0; ok && i < 1000; ++i) {
		if (!client.tick(GetTickCount64(), 1, disconnect_events, error)) {
			disconnected = client.state() == PersistentSession::State::backoff;
			break;
		}
	}
	auto other = ticket;
	other.account_id.fill(7);
	std::vector<std::uint8_t> other_bytes;
	std::vector<std::uint8_t> renewed;
	ticket.expires_at_unix += 60;
	bool replacements = issue_ticket(signing, other, other_bytes, error) && issue_ticket(signing, ticket, renewed, error);
	bool rejected_other = replacements && !client.update_ticket(other_bytes, error);
	bool rejected_invalid = !client.update_ticket({1, 2}, error);
	bool accepted = client.update_ticket(renewed, error);
	check(disconnected && rejected_other && rejected_invalid && accepted,
		"reconnect accepts a renewed ticket only for the original account");
	ok = ok && disconnected && replacements && rejected_other && rejected_invalid && accepted &&
		server.start(port, error) && wait([&] { return client.in_desired_room(); });
	check(ok && client.account_authenticated(), "relay restart reconnects, reauthenticates and rejoins the current match");
	client.stop();
	check(client.state() == PersistentSession::State::disconnected, "stop closes the session");
	auto invalid = bytes;
	invalid.back() ^= 1;
	bool rejected = client.start("127.0.0.1", server.port(), invalid, GetTickCount64(), error);
	std::vector<SessionEvent> events;
	bool auth_failure = false;
	for (int i = 0; rejected && i < 3000; ++i) {
		if (!server.tick(1, error)) { rejected = false; break; }
		if (!client.tick(GetTickCount64(), 1, events, error)) {
			auth_failure = client.state() == PersistentSession::State::backoff &&
				error.find("authentication was rejected") != std::string::npos;
			break;
		}
	}
	check(rejected && auth_failure && !client.account_authenticated(), "invalid account ticket fails closed and enters backoff");
	client.stop();
	secure::Key wrong{};
	wrong.fill(88);
	SetEnvironmentVariableA("VIVOX_RELAY_KEY", ticket_service::hex_encode(wrong.data(), wrong.size()).c_str());
	bool isolated = client.start("127.0.0.1", server.port(), renewed, transport, GetTickCount64(), error) &&
		wait([&] { return client.account_authenticated(); });
	check(isolated, "isolated session uses supplied key rather than unrelated global key");
	const auto isolatedPort = server.port();
	server.close();
	bool isolatedDisconnected = false;
	for (int i = 0; isolated && i < 1000; ++i) {
		if (!client.tick(GetTickCount64(), 1, events, error)) {
			isolatedDisconnected = client.state() == PersistentSession::State::backoff;
			break;
		}
	}
	check(isolatedDisconnected && !client.update_ticket(renewed, error), "isolated credentials cannot be replaced during reconnect");
	SetEnvironmentVariableA("VIVOX_RELAY_KEY", ticket_service::hex_encode(transport.data(), transport.size()).c_str());
	bool restarted = server.start(isolatedPort, error);
	SetEnvironmentVariableA("VIVOX_RELAY_KEY", ticket_service::hex_encode(wrong.data(), wrong.size()).c_str());
	bool reconnected = isolatedDisconnected && restarted && wait([&] { return client.account_authenticated(); });
	check(reconnected, "isolated reconnect keeps the original key despite global key changes");
	client.stop();
	Ticket shortTicket = ticket;
	shortTicket.expires_at_unix = unix_time_now() + 3;
	std::vector<std::uint8_t> shortBytes;
	bool shortStarted = issue_ticket(signing, shortTicket, shortBytes, error) &&
		client.start("127.0.0.1", server.port(), shortBytes, transport, GetTickCount64(), error) &&
		wait([&] { return client.account_authenticated(); });
	bool expiredClosed = false;
	const auto expiryDeadline = GetTickCount64() + 5000;
	while (shortStarted && GetTickCount64() < expiryDeadline) {
		if (!server.tick(2, error)) break;
		if (!client.tick(GetTickCount64(), 2, events, error)) {
			expiredClosed = error == "session ticket expired" &&
				client.state() == PersistentSession::State::backoff && !client.account_authenticated();
			break;
		}
	}
	check(expiredClosed && client.tick(GetTickCount64() + 60000, 0, events, error) &&
		client.state() == PersistentSession::State::backoff && !client.account_authenticated(),
		"expiry closes an active isolated session and prevents reconnect");
	client.stop();
	server.close();
	SetEnvironmentVariableA("VIVOX_RELAY_KEY", ticket_service::hex_encode(transport.data(), transport.size()).c_str());
	SetEnvironmentVariableA("VIVOX_TICKET_KEY", nullptr);
	bool legacy = server.start(0, error) && client.start("127.0.0.1", server.port(), bytes, GetTickCount64(), error) &&
		wait([&] { return client.state() == PersistentSession::State::ready; });
	check(legacy && !client.account_authenticated(), "relay without account authentication is not reported as verified presence");
	legacy = legacy && client.set_room("match", error) && wait([&] { return client.in_desired_room(); }) &&
		client.set_room("", error) && wait([&] { return client.channel().empty() && !client.session().command_pending(); }) &&
		client.set_room("next", error) && wait([&] { return client.in_desired_room(); });
	check(legacy && !client.account_authenticated() && server.connection_count() == 1,
		"relay without account authentication supports audio room transitions on one connection");
	client.stop();
	bool strictStarted = client.start("127.0.0.1", server.port(), renewed, transport, GetTickCount64(), error);
	bool strictRejected = false;
	for (int i = 0; strictStarted && i < 3000; ++i) {
		if (!server.tick(1, error)) break;
		if (!client.tick(GetTickCount64(), 1, events, error)) {
			strictRejected = client.state() == PersistentSession::State::backoff &&
				error.find("authentication was rejected") != std::string::npos;
			break;
		}
	}
	check(strictRejected && !client.account_authenticated(), "isolated mode rejects legacy unauthenticated relay");
	client.stop();
	server.close();
	if ((!ok || !legacy) && !error.empty()) std::fprintf(stderr, "last error: %s\n", error.c_str());
	return failures ? 1 : 0;
}
