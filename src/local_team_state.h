#pragma once
#include <atomic>

namespace voicebypass {

class LocalTeamState {
public:
	bool observe(void* playerState, void* owningPlayer) {
		if (!playerState || !owningPlayer) return false;
		void* localPlayer = localPlayer_.load();
		if (!localPlayer) {
			candidateState_.store(nullptr);
			candidatePlayer_.store(owningPlayer);
			candidateState_.store(playerState);
			return false;
		}
		if (owningPlayer != localPlayer) return false;
		localState_.store(playerState);
		return true;
	}

	void identify_local_player(void* localPlayer) {
		if (localPlayer_.exchange(localPlayer) != localPlayer)
			localState_.store(nullptr);
	}

	void* state_to_retry() const {
		if (void* localState = localState_.load()) return localState;
		void* candidateState = candidateState_.load();
		void* candidatePlayer = candidatePlayer_.load();
		if (candidateState != candidateState_.load()) return nullptr;
		return candidatePlayer == localPlayer_.load() ? candidateState : nullptr;
	}

private:
	std::atomic<void*> localPlayer_{nullptr};
	std::atomic<void*> localState_{nullptr};
	std::atomic<void*> candidatePlayer_{nullptr};
	std::atomic<void*> candidateState_{nullptr};
};

} // namespace voicebypass
