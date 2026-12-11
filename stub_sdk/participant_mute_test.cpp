// Unit tests for AudioBridge's per-participant mute matching (UT4's
// right-click "mute player" UI, Vivox subtype 27). Exercises only the
// pure key-normalization/containment logic in audio_bridge.h; never starts
// the worker thread (set_participant_muted()/is_participant_muted() are
// safe to call on a bridge that was never start()ed), so this needs no
// audio hardware or relay server and is safe to register with CTest.
#include "audio_bridge.h"
#include <cstdio>

int main() {
	int failures = 0;
	auto check = [&](bool value, const char* text) {
		std::printf("%s: %s\n", value ? "PASS" : "FAIL", text);
		if (!value) ++failures;
	};

	stub_sdk::AudioBridge bridge;

	check(!bridge.is_participant_muted("JohnDoe"), "nothing is muted before any mute request");

	stub_sdk::AudioBridge::participant_mute_hook = [](const char* name, const char* id) {
		return (name && std::string(name) == "NativeMuted") || (id && std::string(id) == "id-123");
	};
	check(bridge.is_participant_muted("NativeMuted"), "UT4 native mute list suppresses playback");
	check(!bridge.is_participant_muted("NativeAudible"), "UT4 native mute list leaves other players audible");
	check(bridge.is_participant_muted("AnyName", "id-123"), "UT4 native mute list matches by account id even when the name differs");
	stub_sdk::AudioBridge::participant_mute_hook = nullptr;

	// Models a Vivox-style SIP URI wrapping the same account name that
	// arrives on the wire as a plain display name; both are normalized to
	// lowercased alphanumerics before comparison, so the "sip:"/"."/"@"
	// wrapping must not prevent a match.
	bridge.set_participant_muted("sip:.johndoe.@relay.example.com", true);
	check(bridge.is_participant_muted("JohnDoe"), "muted participant matches despite SIP URI wrapping and case");
	check(bridge.is_participant_muted("johndoe"), "muted participant matches on exact lowercase name");
	check(!bridge.is_participant_muted("SomeoneElse"), "a different display name is not muted");

	bridge.set_participant_muted("sip:.johndoe.@relay.example.com", false);
	check(!bridge.is_participant_muted("JohnDoe"), "unmuting the same URI clears the match");

	// Two independently muted participants must not interfere with each
	// other's mute state.
	bridge.set_participant_muted("sip:.alice.@relay.example.com", true);
	bridge.set_participant_muted("sip:.bob.@relay.example.com", true);
	check(bridge.is_participant_muted("Alice"), "first of two muted participants still matches");
	check(bridge.is_participant_muted("Bob"), "second of two muted participants still matches");
	bridge.set_participant_muted("sip:.alice.@relay.example.com", false);
	check(!bridge.is_participant_muted("Alice"), "unmuting one participant does not affect the other");
	check(bridge.is_participant_muted("Bob"), "the other participant remains muted");

	// An empty/unusable key (e.g. a null participant string normalized to
	// "") must be a safe no-op, never a wildcard that mutes everyone.
	bridge.set_participant_muted("", true);
	check(!bridge.is_participant_muted("Bob2"), "an empty participant key does not mute unrelated names");
	check(!bridge.is_participant_muted(""), "an empty remote name is never reported muted");

	std::printf("%s\n", failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
	return failures == 0 ? 0 : 1;
}
