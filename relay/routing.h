// Isolated in-memory routing state for a future local voice relay.
// This does not open sockets, authenticate clients, or encode audio.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace voice_relay {

using ClientId = std::uint64_t;

enum class Result {
	ok,
	invalid_client,
	invalid_channel,
	capacity_reached,
	not_joined,
	invalid_payload
};

struct Route {
	Result result;
	std::vector<ClientId> recipients;
};

class Routing {
public:
	static constexpr std::size_t max_clients = 64;
	static constexpr std::size_t max_channel_length = 64;
	static constexpr std::size_t max_payload_length = 1200;

	Result join(ClientId client, std::string_view channel) {
		if (client == 0) return Result::invalid_client;
		if (!valid_channel(channel)) return Result::invalid_channel;
		auto existing = clients_.find(client);
		if (existing == clients_.end()) {
			if (clients_.size() == max_clients) return Result::capacity_reached;
			clients_.emplace(client, std::string(channel));
		} else {
			existing->second.assign(channel.data(), channel.size());
		}
		return Result::ok;
	}

	Result leave(ClientId client) {
		if (client == 0) return Result::invalid_client;
		return clients_.erase(client) ? Result::ok : Result::not_joined;
	}

	bool in_channel(ClientId client, std::string_view channel) const {
		auto it = clients_.find(client);
		return it != clients_.end() && it->second == channel;
	}

	Route route(ClientId sender, std::size_t payload_length) const {
		if (sender == 0) return {Result::invalid_client, {}};
		auto source = clients_.find(sender);
		if (source == clients_.end()) return {Result::not_joined, {}};
		if (payload_length == 0 || payload_length > max_payload_length)
			return {Result::invalid_payload, {}};
		Route result{Result::ok, {}};
		for (const auto& client : clients_) {
			if (client.first != sender && client.second == source->second)
				result.recipients.push_back(client.first);
		}
		return result;
	}

private:
	static bool valid_channel(std::string_view channel) {
		if (channel.empty() || channel.size() > max_channel_length) return false;
		for (unsigned char c : channel) {
			if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
				(c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
		}
		return true;
	}

	std::map<ClientId, std::string> clients_;
};

} // namespace voice_relay
