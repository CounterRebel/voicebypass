// Deterministic tests for ticket_service/text_util.h: hex encode/decode and
// the minimal flat-JSON string-field reader/writer. No network, no sockets.
#include "text_util.h"
#include <cstdio>
#include <string>
#include <vector>

namespace {
int failures = 0;

void check(bool value, const char* text) {
	std::printf("%s: %s\n", value ? "PASS" : "FAIL", text);
	if (!value) ++failures;
}
}

int main() {
	using namespace ticket_service;

	std::vector<std::uint8_t> bytes{0x00, 0x1A, 0xFF, 0x7B};
	check(hex_encode(bytes.data(), bytes.size()) == "001aff7b", "hex_encode matches expected lowercase digits");

	std::uint8_t decoded[4]{};
	check(hex_decode("001AFF7b", decoded, 4) && decoded[0] == 0x00 && decoded[1] == 0x1A &&
		decoded[2] == 0xFF && decoded[3] == 0x7B, "hex_decode accepts mixed case and round-trips");
	check(!hex_decode("001AFF7", decoded, 4), "hex_decode rejects the wrong length");
	check(!hex_decode("001AFFZZ", decoded, 4), "hex_decode rejects non-hex characters");

	std::string value;
	check(json_string_field(R"({"exchange_code":"abc123"})", "exchange_code", value) && value == "abc123",
		"json_string_field reads a simple string value");
	check(json_string_field(R"({ "a":"1", "exchange_code" : "xyz" , "b":"2"})", "exchange_code", value) &&
		value == "xyz", "json_string_field tolerates surrounding fields and whitespace");
	check(json_string_field(R"({"account_id":"ab\"cd\\ef"})", "account_id", value) && value == "ab\"cd\\ef",
		"json_string_field unescapes \\\" and \\\\");
	check(!json_string_field(R"({"exchange_code":"abc123"})", "missing_field", value),
		"json_string_field fails closed when the field is absent");
	check(!json_string_field(R"({"exchange_code":123})", "exchange_code", value),
		"json_string_field rejects a non-string value rather than guessing");
	check(!json_string_field(R"({"exchange_code":"unterminated)", "exchange_code", value),
		"json_string_field fails closed on a truncated/unterminated string");
	check(!json_string_field(R"({"exchange_code":"bad\nescape"})", "exchange_code", value),
		"json_string_field rejects unsupported escape sequences");

	check(json_object_single_field("ticket", "deadbeef") == R"({"ticket":"deadbeef"})",
		"json_object_single_field builds the expected minimal object");
	check(json_object_single_field("error", "said \"hi\"") == R"({"error":"said \"hi\""})",
		"json_object_single_field escapes quotes in the value");

	std::printf("%s\n", failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
	return failures == 0 ? 0 : 1;
}
