// Shared-memory contract between vivoxsdk_x64.dll (writer: it already knows
// local-mic speaking/energy via stub_sdk::AudioBridge::activity_hook) and the
// version.dll proxy/hook DLL (reader: it owns the D3D11 Present hook that
// draws the "mic active" overlay). The two DLLs are unrelated build targets
// loaded into the same UT4 process, so a named file mapping is the simplest
// way to pass the tiny bit of state across that boundary without either
// target depending on the other's headers/build system.
#pragma once
#include <windows.h>
#include <cstddef>

namespace vb_mic_overlay {

enum SpeakerColor : LONG {
	color_yellow = 0,
	color_red = 1,
	color_blue = 2,
	color_unknown = 255
};

constexpr std::size_t kMaxSpeakers = 8;
constexpr std::size_t kMaxMutedPlayers = 64;

struct SpeakerState {
	volatile LONG speaking;    // 0/1, published last with InterlockedExchange
	LONG color;                // SpeakerColor
	ULONGLONG senderId;        // 0 for the local player
	ULONGLONG updatedTick;     // GetTickCount64(), used to expire stale remote rows
	double energy;
	wchar_t displayName[64];
};

struct MutedPlayerState {
	wchar_t displayName[64];
};

struct MicState {
	volatile LONG generation;  // incremented after any speaker-slot update
	SpeakerState speakers[kMaxSpeakers];
	// Published after localTeamColor by the authoritative local-player hook.
	// The Vivox bridge ignores assignments older than the current match room.
	volatile LONGLONG localTeamUpdatedTick;
	volatile LONG localTeamColor;
	// Odd while version.dll is rewriting the list, even when a consistent
	// snapshot is available to vivoxsdk_x64.dll.
	volatile LONG mutedGeneration;
	volatile LONG mutedCount;
	MutedPlayerState mutedPlayers[kMaxMutedPlayers];
};

// V5 separates authoritative team state from the displayed local speaker color.
inline const wchar_t* kMappingName = L"Local\\VoiceBypassMicStateV5";

// Opens (creating if necessary) the shared mapping. Safe to call from either
// side in either order: CreateFileMappingW returns a handle to the existing
// object (with GetLastError()==ERROR_ALREADY_EXISTS) if the other DLL already
// created it. Returns nullptr on failure; *outState is only valid when the
// returned handle is non-null.
inline HANDLE OpenMicStateMapping(MicState** outState) {
	*outState = nullptr;
	HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
		0, sizeof(MicState), kMappingName);
	if (!mapping) return nullptr;
	bool alreadyExisted = (GetLastError() == ERROR_ALREADY_EXISTS);
	void* view = MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(MicState));
	if (!view) { CloseHandle(mapping); return nullptr; }
	if (!alreadyExisted) ZeroMemory(view, sizeof(MicState));
	*outState = reinterpret_cast<MicState*>(view);
	return mapping;
}

} // namespace vb_mic_overlay
