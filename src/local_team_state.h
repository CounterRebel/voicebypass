#pragma once
#include <mutex>
#include <unordered_map>

namespace voicebypass {

class LocalTeamState {
public:
	bool observe(void* playerState, void* owningPlayer) {
		if (!playerState || !owningPlayer) return false;
		std::lock_guard<std::mutex> guard(lock_);
		if (!localPlayer_) {
			candidates_[owningPlayer] = playerState;
			return false;
		}
		if (owningPlayer != localPlayer_) return false;
		localState_ = playerState;
		candidates_.erase(owningPlayer);
		return true;
	}

	void identify_local_player(void* localPlayer) {
		std::lock_guard<std::mutex> guard(lock_);
		if (localPlayer_ != localPlayer) localState_ = nullptr;
		localPlayer_ = localPlayer;
	}

	void invalidate(void* playerState) {
		if (!playerState) return;
		std::lock_guard<std::mutex> guard(lock_);
		if (localState_ == playerState) localState_ = nullptr;
		for (auto it = candidates_.begin(); it != candidates_.end(); ) {
			if (it->second == playerState) it = candidates_.erase(it);
			else ++it;
		}
	}

	void* current_state() const {
		std::lock_guard<std::mutex> guard(lock_);
		if (localState_) return localState_;
		if (!localPlayer_) return nullptr;
		auto candidate = candidates_.find(localPlayer_);
		return candidate == candidates_.end() ? nullptr : candidate->second;
	}

	void* state_to_retry() const {
		std::lock_guard<std::mutex> guard(lock_);
		if (localState_ || !localPlayer_) return nullptr;
		auto candidate = candidates_.find(localPlayer_);
		return candidate == candidates_.end() ? nullptr : candidate->second;
	}

private:
	mutable std::mutex lock_;
	void* localPlayer_ = nullptr;
	void* localState_ = nullptr;
	std::unordered_map<void*, void*> candidates_;
};

} // namespace voicebypass
