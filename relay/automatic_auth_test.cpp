#include "client.h"
#include "server.h"
#include "session.h"
#include "../ticket_service/text_util.h"
#include <cstdio>

using namespace voice_relay;
namespace p = voice_relay::protocol;

int main() {
	secure::Key transport{}, signing{};
	transport.fill(17);
	signing.fill(39);
	std::string error;
	auto check = [](bool ok, const char* name) {
		std::printf("%s: %s\n", ok ? "PASS" : "FAIL", name);
		return ok;
	};
	SetEnvironmentVariableA("VIVOX_RELAY_KEY", ticket_service::hex_encode(transport.data(), transport.size()).c_str());
	SetEnvironmentVariableA("VIVOX_TICKET_KEY", ticket_service::hex_encode(signing.data(), signing.size()).c_str());
	Server server;
	if (!check(server.start(0, error), "environment startup enables ticket enforcement")) return 1;
	Client client;
	if (!client.connect_loopback(server.port(), transport, error)) return 1;
	for (int i=0; i<2000 && client.state()!=Client::State::connected; ++i) {
		if (!server.tick(1,error) || !client.tick(1,error)) return 1;
	}
	auto exchange = [&](const Frame& request, std::uint8_t status) {
		if (!client.enqueue(request,error)) return false;
		Frame response;
		for (int i=0;i<2000;++i) {
			if (!server.tick(1,error) || !client.tick(1,error)) return false;
			if (client.pop(response)) return response.type==p::reply && response.payload==std::vector<std::uint8_t>{request.type,status};
		}
		return false;
	};
	if (!check(exchange(Frame{p::join,{'r'}},static_cast<std::uint8_t>(p::Status::unauthenticated)),"join blocked before account authentication")) return 1;
	Ticket ticket;
	ticket.account_id.fill(5);
	ticket.expires_at_unix=unix_time_now()+60;
	std::vector<std::uint8_t> bytes;
	if (!issue_ticket(signing,ticket,bytes,error)) return 1;
	auto invalid=bytes;
	invalid.back()^=1;
	if (!check(exchange(Frame{p::auth_ticket,invalid},static_cast<std::uint8_t>(p::Status::invalid_payload)),"tampered ticket rejected")) return 1;
	if (!check(exchange(Frame{p::auth_ticket,bytes},0),"issued ticket accepted")) return 1;
	if (!check(exchange(Frame{p::join,{'r'}},0),"authenticated account can join")) return 1;
	if (!check(exchange(Frame{p::leave,{}},0),"authenticated account can leave a match")) return 1;
	if (!check(exchange(Frame{p::audio,{1}},static_cast<std::uint8_t>(p::Status::not_joined)),
		"unjoined authenticated account cannot send audio")) return 1;
	if (!check(exchange(Frame{p::join,{'b'}},0),"same connection can join another match without reauthentication")) return 1;
	if (!check(exchange(Frame{p::leave,{}},0),"account can leave the second match")) return 1;
	client.close();
	if (!client.connect_loopback(server.port(), transport, error)) return 1;
	for (int i=0; i<2000 && client.state()!=Client::State::connected; ++i) {
		if (!server.tick(1,error) || !client.tick(1,error)) return 1;
	}
	if (!check(exchange(Frame{p::join,{'r'}},static_cast<std::uint8_t>(p::Status::unauthenticated)),
		"a new connection must authenticate again")) return 1;
	if (!check(exchange(Frame{p::auth_ticket,bytes},0) && exchange(Frame{p::join,{'r'}},0),
		"reauthenticated account can join after reconnect")) return 1;
	client.close();
	Session session;
	if (!session.connect("127.0.0.1", server.port(), transport, error)) return 1;
	for (int i=0; i<2000 && session.connection_state()!=Client::State::connected; ++i) {
		if (!server.tick(1,error) || !session.tick(1,error)) return 1;
	}
	auto ticket_reply = [&](const std::vector<std::uint8_t>& candidate, p::Status expected) {
		if (!session.send_ticket(candidate,error) || !session.ticket_pending() || session.send_ticket(candidate,error)) return false;
		SessionEvent event;
		for (int i=0; i<2000; ++i) {
			if (!server.tick(1,error) || !session.tick(1,error)) return false;
			auto result = session.next_event(event,error);
			if (result == Session::EventResult::error) return false;
			if (result == Session::EventResult::event)
				return event.kind == SessionEvent::Kind::reply && event.command == p::auth_ticket &&
					event.status == expected && !session.ticket_pending();
		}
		return false;
	};
	if (!check(ticket_reply(invalid,p::Status::invalid_payload), "session observes rejected account authentication")) return 1;
	if (!check(ticket_reply(bytes,p::Status::ok), "session observes successful account authentication")) return 1;
	if (!session.send_ticket(bytes,error) || !session.ticket_pending()) return 1;
	session.close();
	if (!check(!session.ticket_pending(), "closing a session clears pending authentication")) return 1;
	server.close();
	const std::string path=secure::enrolled_key_path();
	if (GetFileAttributesA(path.c_str())!=INVALID_FILE_ATTRIBUTES) {
		std::fprintf(stderr,"Refusing to overwrite existing enrolled credentials in test.\n");
		return 1;
	}
	if (!TicketStore::save(std::vector<std::uint8_t>(transport.begin(),transport.end()),error,path)) return 1;
	SetEnvironmentVariableA("VIVOX_RELAY_KEY",nullptr);
	secure::Key loaded{};
	bool ok=secure::load_key_from_environment(loaded,error) && loaded==transport;
	TicketStore::clear(path);
	if (!check(ok,"DPAPI-enrolled transport key loads without manual environment key")) return 1;
	SetEnvironmentVariableA("VIVOX_TICKET_KEY","bad");
	if (!check(!server.start(0,error),"missing relay credentials fail closed")) return 1;
	SetEnvironmentVariableA("VIVOX_RELAY_KEY",ticket_service::hex_encode(transport.data(),transport.size()).c_str());
	if (!check(!server.start(0,error),"malformed signing key fails closed")) return 1;
	return 0;
}
