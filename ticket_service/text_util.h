// Minimal, dependency-free text helpers for the ticket-issuing service:
// hex encode/decode and a deliberately tiny JSON string-field reader.
//
// The JSON reader is NOT a general parser. It only extracts a named string
// value from a single flat JSON object (e.g. {"exchange_code":"abc123"}),
// which is all the service's request/response bodies ever need. It rejects
// anything it cannot confidently handle rather than guessing.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace ticket_service {

inline std::string hex_encode(const std::uint8_t* data, std::size_t length) {
	static const char* digits = "0123456789abcdef";
	std::string text;
	text.reserve(length * 2);
	for (std::size_t i = 0; i < length; ++i) {
		text.push_back(digits[data[i] >> 4]);
		text.push_back(digits[data[i] & 0x0F]);
	}
	return text;
}

inline int hex_value(char value) {
	if (value >= '0' && value <= '9') return value - '0';
	if (value >= 'a' && value <= 'f') return value - 'a' + 10;
	if (value >= 'A' && value <= 'F') return value - 'A' + 10;
	return -1;
}

// Decodes exactly byte_count*2 hex characters from text into bytes.
// Fails (returns false) on any wrong length or non-hex character.
inline bool hex_decode(std::string_view text, std::uint8_t* bytes, std::size_t byte_count) {
	if (text.size() != byte_count * 2) return false;
	for (std::size_t i = 0; i < byte_count; ++i) {
		int high = hex_value(text[i * 2]);
		int low = hex_value(text[i * 2 + 1]);
		if (high < 0 || low < 0) return false;
		bytes[i] = static_cast<std::uint8_t>((high << 4) | low);
	}
	return true;
}

// Finds "name":"value" in a flat JSON object and returns the unescaped
// value. Supports only the escapes that can appear in the identifiers this
// service deals with (\" and \\); any other backslash sequence is rejected
// so callers never silently misinterpret truncated/garbled input.
inline bool json_string_field(std::string_view json, std::string_view name, std::string& value) {
	const std::string needle = "\"" + std::string(name) + "\"";
	std::size_t key_pos = json.find(needle);
	if (key_pos == std::string_view::npos) return false;
	std::size_t cursor = key_pos + needle.size();
	cursor = json.find_first_not_of(" \t\r\n", cursor);
	if (cursor == std::string_view::npos || json[cursor] != ':') return false;
	++cursor;
	cursor = json.find_first_not_of(" \t\r\n", cursor);
	if (cursor == std::string_view::npos || json[cursor] != '"') return false;
	++cursor;
	std::string result;
	while (cursor < json.size()) {
		char c = json[cursor];
		if (c == '"') {
			value = std::move(result);
			return true;
		}
		if (c == '\\') {
			if (cursor + 1 >= json.size()) return false;
			char next = json[cursor + 1];
			if (next != '"' && next != '\\') return false;
			result.push_back(next);
			cursor += 2;
			continue;
		}
		// Reject raw control characters; valid JSON would escape them.
		if (static_cast<unsigned char>(c) < 0x20) return false;
		result.push_back(c);
		++cursor;
	}
	return false;
}

// Builds {"name":"value"} with minimal escaping (\" and \\ only -- the only
// characters this service ever places into a response value: hex digests
// and short human-readable error text we control ourselves).
inline std::string json_object_single_field(std::string_view name, std::string_view value) {
	std::string json = "{\"";
	json.append(name);
	json.append("\":\"");
	for (char c : value) {
		if (c == '"' || c == '\\') json.push_back('\\');
		json.push_back(c);
	}
	json.append("\"}");
	return json;
}

} // namespace ticket_service
