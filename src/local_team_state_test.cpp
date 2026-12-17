#include "local_team_state.h"
#include <cstdio>

int main() {
	voicebypass::LocalTeamState state;
	int localPlayer = 0;
	int remotePlayer = 0;
	int firstPlayerState = 0;
	int replacementPlayerState = 0;
	int failures = 0;

	auto check = [&](bool condition, const char* label) {
		std::printf("%s: %s\n", condition ? "PASS" : "FAIL", label);
		if (!condition) ++failures;
	};

	check(!state.observe(&firstPlayerState, &localPlayer),
		"team callback waits when local player is not identified yet");
	check(!state.observe(&replacementPlayerState, &remotePlayer),
		"remote callback is retained separately before local player discovery");
	check(state.state_to_retry() == nullptr,
		"candidate is not trusted before local player discovery");
	state.identify_local_player(&localPlayer);
	check(state.state_to_retry() == &firstPlayerState,
		"candidate is retained after local player discovery");
	check(state.observe(state.state_to_retry(), &localPlayer),
		"retained candidate is promoted on retry");
	check(state.state_to_retry() == nullptr,
		"promoted local player state is not retried after discovery");
	check(state.current_state() == &firstPlayerState,
		"current local player state remains available for refresh polling");
	check(state.observe(&replacementPlayerState, &localPlayer),
		"replacement local player state is accepted");
	check(state.state_to_retry() == nullptr,
		"replacement local player state is accepted without becoming a retry candidate");
	check(state.current_state() == &replacementPlayerState,
		"current state follows a local PlayerState replacement");
	check(!state.observe(&firstPlayerState, &remotePlayer),
		"state owned by another player is rejected");
	check(state.state_to_retry() == nullptr,
		"rejected remote state does not create a retry candidate");

	return failures ? 1 : 0;
}
