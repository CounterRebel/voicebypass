// d3d_overlay.cpp - draws active local and remote voice participants near the
// center-left edge of the screen, including their UT4 names and team colors.
//
// Why this exists: UT4's native speaking-HUD icon is driven entirely by the
// native IOnlineVoice stack, which must stay disabled (see
// src\client_installer.cpp's Engine.ini patch and build-status.txt) because
// enabling it fights this project's own WASAPI capture for ownership of the
// G733 microphone device and hangs matches. With native voice off there is no
// native data source for the icon, so this hooks the game's own D3D11
// swapchain Present call and draws a replacement overlay directly into each
// frame, driven by this project's own speaking/energy signal (published by
// vivoxsdk_x64.dll into mic_overlay_shared.h's named shared memory).
#include "voicebypass.h"
#include "../mic_overlay_shared.h"
#include "local_team_state.h"
#include "overlay_vs.h"
#include "overlay_ps.h"
#include <d3d11.h>
#include <dxgi.h>
#include <cstdio>
#include <cstdint>
#include <vector>
#include <cwchar>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")

extern "C" {
#include <MinHook.h>
}

namespace {

using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using NotifyTeamChangedFn = void(__fastcall*)(void*);
struct UnrealFString {
	const wchar_t* data;
	std::int32_t count;
	std::int32_t capacity;
};
struct UnrealFStringArray {
	const UnrealFString* data;
	std::int32_t count;
	std::int32_t capacity;
};
using GameMutePlayerFn = void(__fastcall*)(void*, const UnrealFString&);
using UpdateVoiceMuteListFn = void(__fastcall*)(void*);
using GameMuteListOffsetFn = unsigned int(*)();
PresentFn g_origPresent = nullptr;
NotifyTeamChangedFn g_origNotifyTeamChanged = nullptr;
GameMutePlayerFn g_origGameMutePlayer = nullptr;
UpdateVoiceMuteListFn g_origUpdateVoiceMuteList = nullptr;
GameMuteListOffsetFn g_gameMuteListOffset = nullptr;
voicebypass::LocalTeamState g_localTeamState;

constexpr std::size_t kPlayerStateOwnerOffset = 0x98;
constexpr std::size_t kPlayerControllerPlayerOffset = 0x3F0;
constexpr std::size_t kPlayerStateTeamOffset = 0x440;
constexpr std::size_t kTeamInfoIndexOffset = 0x390;

HANDLE g_micMapping = nullptr;
vb_mic_overlay::MicState* g_micState = nullptr;
LONG g_micMappingAttempted = 0;

bool EnsureMicMapping() {
	if (!g_micMapping && InterlockedCompareExchange(&g_micMappingAttempted, 1, 0) == 0) {
		g_micMapping = vb_mic_overlay::OpenMicStateMapping(&g_micState);
		if (g_micMapping && g_micState) {
			// The named mapping can outlive a previous UT4 process. Do not let
			// that process's team assignment be reused before this process has
			// observed its own local PlayerState.
			InterlockedExchange(&g_micState->localTeamColor, vb_mic_overlay::color_unknown);
			InterlockedExchange64(&g_micState->localTeamUpdatedTick, 0);
		}
	}
	return g_micMapping && g_micState;
}

void PublishLocalTeam(LONG color) {
	if (!EnsureMicMapping()) return;
	InterlockedExchange(&g_micState->localTeamColor, color);
	InterlockedExchange64(&g_micState->localTeamUpdatedTick, static_cast<LONGLONG>(GetTickCount64()));
	InterlockedIncrement(&g_micState->generation);
}

void PublishNativeMuteList(void* localPlayer) {
	if (!localPlayer || !g_gameMuteListOffset) return;
	wchar_t names[vb_mic_overlay::kMaxMutedPlayers][64]{};
	LONG count = 0;
	__try {
		const unsigned int offset = g_gameMuteListOffset();
		const auto* bytes = static_cast<const std::uint8_t*>(localPlayer);
		const auto* list = reinterpret_cast<const UnrealFStringArray*>(bytes + offset);
		if (list->count < 0 || list->count > 1024 || (list->count > 0 && !list->data)) return;
		const std::int32_t limit = list->count < static_cast<std::int32_t>(vb_mic_overlay::kMaxMutedPlayers) ?
			list->count : static_cast<std::int32_t>(vb_mic_overlay::kMaxMutedPlayers);
		for (std::int32_t i = 0; i < limit; ++i) {
			const UnrealFString& name = list->data[i];
			if (!name.data || name.count <= 0 || name.count > 1024) continue;
			std::size_t length = static_cast<std::size_t>(name.count);
			if (length > 0 && name.data[length - 1] == L'\0') --length;
			if (length == 0) continue;
			if (length >= std::size(names[0])) length = std::size(names[0]) - 1;
			wmemcpy(names[count], name.data, length);
			names[count][length] = L'\0';
			++count;
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		VB_LOG("[overlay] native game mute list read faulted code=0x%08lX",
			static_cast<unsigned long>(GetExceptionCode()));
		return;
	}
	if (!EnsureMicMapping()) return;
	InterlockedIncrement(&g_micState->mutedGeneration);
	ZeroMemory(g_micState->mutedPlayers, sizeof(g_micState->mutedPlayers));
	for (LONG i = 0; i < count; ++i)
		wcsncpy_s(g_micState->mutedPlayers[i].displayName, names[i], _TRUNCATE);
	InterlockedExchange(&g_micState->mutedCount, count);
	MemoryBarrier();
	InterlockedIncrement(&g_micState->mutedGeneration);
	VB_LOG("[overlay] native game mute list published count=%ld", count);
}

bool TryReadLocalTeam(void* playerState, std::uint8_t* team, LONG* color) {
	if (!playerState || !team || !color) return false;
	__try {
		const auto* state = static_cast<const std::uint8_t*>(playerState);
		void* owner = *reinterpret_cast<void* const*>(state + kPlayerStateOwnerOffset);
		if (!owner) return false;
		const auto* controller = static_cast<const std::uint8_t*>(owner);
		void* player = *reinterpret_cast<void* const*>(controller + kPlayerControllerPlayerOffset);
		if (!g_localTeamState.observe(playerState, player)) return false;

		void* teamInfo = *reinterpret_cast<void* const*>(state + kPlayerStateTeamOffset);
		if (!teamInfo) {
			*team = 255;
			*color = vb_mic_overlay::color_unknown;
			return true;
		}

		const auto* teamObject = static_cast<const std::uint8_t*>(teamInfo);
		*team = *(teamObject + kTeamInfoIndexOffset);
		*color = vb_mic_overlay::color_unknown;
		if (*team == 0) *color = vb_mic_overlay::color_red;
		else if (*team == 1) *color = vb_mic_overlay::color_blue;
		return true;
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		VB_LOG("[overlay] local team state read faulted code=0x%08lX state=%p",
			static_cast<unsigned long>(GetExceptionCode()), playerState);
		g_localTeamState.invalidate(playerState);
		return false;
	}
}

void RefreshLocalTeam(void* playerState) {
	std::uint8_t team = 255;
	LONG color = vb_mic_overlay::color_unknown;
	if (!TryReadLocalTeam(playerState, &team, &color) || !EnsureMicMapping()) return;
	const LONGLONG updated = InterlockedCompareExchange64(&g_micState->localTeamUpdatedTick, 0, 0);
	const LONG previous = InterlockedCompareExchange(&g_micState->localTeamColor, 0, 0);
	// UT4 briefly exposes Team=255 while a player is being removed and
	// re-created during a team switch. Do not replace a valid assignment with
	// that transient value; the next real team callback will publish the new
	// route without risking a stale or empty voice team.
	if (color == vb_mic_overlay::color_unknown && updated != 0) {
		VB_LOG("[overlay] ignoring transient unknown local team team=%u", static_cast<unsigned>(team));
		return;
	}
	if (previous != color || updated == 0) {
		PublishLocalTeam(color);
		VB_LOG("[overlay] local team assignment team=%u color=%ld", static_cast<unsigned>(team), color);
	}
}

void RefreshRememberedLocalTeam() {
	if (void* playerState = g_localTeamState.state_to_retry()) RefreshLocalTeam(playerState);
}

void __fastcall NotifyTeamChangedDetour(void* playerState) {
	g_origNotifyTeamChanged(playerState);
	RefreshLocalTeam(playerState);
}

void __fastcall GameMutePlayerDetour(void* localPlayer, const UnrealFString& playerName) {
	g_localTeamState.identify_local_player(localPlayer);
	g_origGameMutePlayer(localPlayer, playerName);
	PublishNativeMuteList(localPlayer);
	__try {
		VB_LOG("[overlay] GameMutePlayer applied target=%.*ls",
			playerName.data && playerName.count > 0 ? playerName.count - 1 : 0,
			playerName.data ? playerName.data : L"");
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		VB_LOG("[overlay] GameMutePlayer target log faulted");
	}
}

void __fastcall UpdateVoiceMuteListDetour(void* localPlayer) {
	g_localTeamState.identify_local_player(localPlayer);
	g_origUpdateVoiceMuteList(localPlayer);
	PublishNativeMuteList(localPlayer);
	VB_LOG("[overlay] UpdateVoiceMuteList applied");
}

DWORD WINAPI InstallGameStateHooksThread(LPVOID) {
	bool teamHookInstalled = false;
	bool muteHookInstalled = false;
	bool muteListHookInstalled = false;
	for (int attempt = 0; attempt < 600 && (!teamHookInstalled || !muteHookInstalled || !muteListHookInstalled); ++attempt) {
		HMODULE game = GetModuleHandleW(L"UE4-UnrealTournament-Win64-Shipping.dll");
		if (game) {
			if (!teamHookInstalled) {
				void* notify = reinterpret_cast<void*>(GetProcAddress(game,
					"?NotifyTeamChanged_Implementation@AUTPlayerState@@UEAAXXZ"));
				if (notify &&
					MH_CreateHook(notify, &NotifyTeamChangedDetour,
						reinterpret_cast<void**>(&g_origNotifyTeamChanged)) == MH_OK &&
					MH_EnableHook(notify) == MH_OK) {
					teamHookInstalled = true;
					VB_LOG("[overlay] AUTPlayerState::NotifyTeamChanged_Implementation hook installed at %p", notify);
				}
			}
			if (!muteHookInstalled) {
				void* mute = reinterpret_cast<void*>(GetProcAddress(game,
					"?GameMutePlayer@UUTLocalPlayer@@QEAAXAEBVFString@@@Z"));
				g_gameMuteListOffset = reinterpret_cast<GameMuteListOffsetFn>(GetProcAddress(game,
					"?__PPO__GameMuteList@UUTLocalPlayer@@SAIXZ"));
				if (mute && g_gameMuteListOffset &&
					MH_CreateHook(mute, &GameMutePlayerDetour,
						reinterpret_cast<void**>(&g_origGameMutePlayer)) == MH_OK &&
					MH_EnableHook(mute) == MH_OK) {
					muteHookInstalled = true;
					VB_LOG("[overlay] UUTLocalPlayer::GameMutePlayer hook installed at %p", mute);
				}
			}
			if (!muteListHookInstalled) {
				void* updateMuteList = reinterpret_cast<void*>(GetProcAddress(game,
					"?UpdateVoiceMuteList@UUTLocalPlayer@@QEAAXXZ"));
				if (updateMuteList && g_gameMuteListOffset &&
					MH_CreateHook(updateMuteList, &UpdateVoiceMuteListDetour,
						reinterpret_cast<void**>(&g_origUpdateVoiceMuteList)) == MH_OK &&
					MH_EnableHook(updateMuteList) == MH_OK) {
					muteListHookInstalled = true;
					VB_LOG("[overlay] UUTLocalPlayer::UpdateVoiceMuteList hook installed at %p", updateMuteList);
				}
			}
		}
		if (!teamHookInstalled || !muteHookInstalled || !muteListHookInstalled) Sleep(100);
	}
	if (!teamHookInstalled) VB_LOG("[overlay] failed to install AUTPlayerState team hook");
	if (!muteHookInstalled) VB_LOG("[overlay] failed to install UUTLocalPlayer game-mute hook");
	if (!muteListHookInstalled) VB_LOG("[overlay] failed to install UUTLocalPlayer voice-mute-list hook");
	return 0;
}

struct Vertex { float x, y, u, v; };

// D3D11 resources, created once on the first Present call that hands us a
// real device/context. Never torn down: the process exits when UT4 does.
ID3D11Device*        g_device = nullptr;
ID3D11DeviceContext*  g_context = nullptr;
ID3D11VertexShader*   g_vs = nullptr;
ID3D11PixelShader*    g_ps = nullptr;
ID3D11InputLayout*    g_layout = nullptr;
ID3D11Buffer*         g_vb = nullptr;
ID3D11ShaderResourceView* g_srv = nullptr;
ID3D11SamplerState*   g_sampler = nullptr;
ID3D11BlendState*     g_blend = nullptr;
bool g_initFailed = false;
bool g_textureBuilt = false;
std::size_t g_activeRows = 0;

constexpr int kTexW = 240;
constexpr int kRowH = 56;
constexpr int kTexH = kRowH * static_cast<int>(vb_mic_overlay::kMaxSpeakers);

struct OverlaySpeaker {
	wchar_t name[64];
	LONG color;
};

COLORREF SpeakerColor(LONG color) {
	if (color == vb_mic_overlay::color_red) return RGB(235, 65, 65);
	if (color == vb_mic_overlay::color_blue) return RGB(70, 145, 255);
	if (color == vb_mic_overlay::color_unknown) return RGB(170, 170, 170);
	return RGB(245, 205, 55);
}

bool RenderOverlayBitmap(const OverlaySpeaker* speakers, std::size_t count,
	std::uint8_t* outBgra) {
	HDC screenDc = GetDC(nullptr);
	if (!screenDc) return false;
	HDC memDc = CreateCompatibleDC(screenDc);
	BITMAPINFO bmi{};
	bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bmi.bmiHeader.biWidth = kTexW;
	bmi.bmiHeader.biHeight = -kTexH;
	bmi.bmiHeader.biPlanes = 1;
	bmi.bmiHeader.biBitCount = 32;
	bmi.bmiHeader.biCompression = BI_RGB;
	void* bits = nullptr;
	HBITMAP bmp = CreateDIBSection(memDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
	if (!bmp) { DeleteDC(memDc); ReleaseDC(nullptr, screenDc); return false; }
	HGDIOBJ oldBmp = SelectObject(memDc, bmp);
	RECT full{ 0, 0, kTexW, kTexH };
	FillRect(memDc, &full, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));

	HFONT font = CreateFontW(20, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
		DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
		CLEARTYPE_NATURAL_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
	HGDIOBJ oldFont = SelectObject(memDc, font);
	SetTextColor(memDc, RGB(255, 255, 255));
	SetBkMode(memDc, TRANSPARENT);

	for (std::size_t row = 0; row < count; ++row) {
		int y = static_cast<int>(row) * kRowH;
		COLORREF color = SpeakerColor(speakers[row].color);
		HBRUSH micBrush = CreateSolidBrush(color);
		HPEN micPen = CreatePen(PS_SOLID, 3, color);
		HGDIOBJ oldBrush = SelectObject(memDc, micBrush);
		HGDIOBJ oldPen = SelectObject(memDc, micPen);
		const int capX0 = 6, capX1 = 26, capY0 = y + 6, capY1 = y + 34;
		RoundRect(memDc, capX0, capY0, capX1, capY1, 16, 16);
		Arc(memDc, capX0 - 4, capY0 + 6, capX1 + 4, capY1 + 14,
			capX1 + 4, capY0 + 12, capX0 - 4, capY0 + 12);
		MoveToEx(memDc, (capX0 + capX1) / 2, capY1 + 10, nullptr);
		LineTo(memDc, (capX0 + capX1) / 2, capY1 + 18);
		MoveToEx(memDc, (capX0 + capX1) / 2 - 7, capY1 + 18, nullptr);
		LineTo(memDc, (capX0 + capX1) / 2 + 7, capY1 + 18);
		SelectObject(memDc, oldBrush);
		SelectObject(memDc, oldPen);
		DeleteObject(micBrush);
		DeleteObject(micPen);
		RECT textRect{ 40, y, kTexW, y + kRowH };
		DrawTextW(memDc, speakers[row].name, -1, &textRect,
			DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
	}

	SelectObject(memDc, oldFont);
	DeleteObject(font);
	GdiFlush();
	const std::uint8_t* src = reinterpret_cast<const std::uint8_t*>(bits);
	for (int i = 0; i < kTexW * kTexH; ++i) {
		std::uint8_t b = src[i * 4 + 0];
		std::uint8_t g = src[i * 4 + 1];
		std::uint8_t r = src[i * 4 + 2];
		std::uint8_t a = (b > g ? (b > r ? b : r) : (g > r ? g : r));
		outBgra[i * 4 + 0] = b;
		outBgra[i * 4 + 1] = g;
		outBgra[i * 4 + 2] = r;
		outBgra[i * 4 + 3] = a;
	}

	SelectObject(memDc, oldBmp);
	DeleteObject(bmp);
	DeleteDC(memDc);
	ReleaseDC(nullptr, screenDc);
	return true;
}

void ReleaseTextureResources() {
	if (g_srv) { g_srv->Release(); g_srv = nullptr; }
}

void EnsureOverlayTexture() {
	OverlaySpeaker current[vb_mic_overlay::kMaxSpeakers]{};
	std::size_t count = 0;
	ULONGLONG now = GetTickCount64();
	if (g_micState) {
		for (std::size_t i = 0; i < vb_mic_overlay::kMaxSpeakers; ++i) {
			const auto& slot = g_micState->speakers[i];
			if (!slot.speaking) continue;
			if (i != 0 && now - slot.updatedTick > 1200) continue;
			wcsncpy_s(current[count].name, slot.displayName[0] ? slot.displayName : L"Player", _TRUNCATE);
			current[count].color = slot.color;
			++count;
		}
	}
	g_activeRows = count;
	if (count == 0) return;

	static OverlaySpeaker cached[vb_mic_overlay::kMaxSpeakers]{};
	static std::size_t cachedCount = 0;
	bool changed = !g_textureBuilt || count != cachedCount;
	for (std::size_t i = 0; i < count && !changed; ++i) {
		changed = current[i].color != cached[i].color || wcscmp(current[i].name, cached[i].name) != 0;
	}
	if (!changed) return;
	memcpy(cached, current, sizeof(current));
	cachedCount = count;

	std::vector<std::uint8_t> pixels(static_cast<size_t>(kTexW) * kTexH * 4);
	if (!RenderOverlayBitmap(current, count, pixels.data())) return;
	ReleaseTextureResources();
	D3D11_TEXTURE2D_DESC desc{};
	desc.Width = kTexW;
	desc.Height = kTexH;
	desc.MipLevels = 1;
	desc.ArraySize = 1;
	desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	desc.SampleDesc.Count = 1;
	desc.Usage = D3D11_USAGE_IMMUTABLE;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	D3D11_SUBRESOURCE_DATA init{};
	init.pSysMem = pixels.data();
	init.SysMemPitch = kTexW * 4;
	ID3D11Texture2D* tex = nullptr;
	if (FAILED(g_device->CreateTexture2D(&desc, &init, &tex))) return;
	HRESULT hr = g_device->CreateShaderResourceView(tex, nullptr, &g_srv);
	tex->Release();
	if (FAILED(hr)) return;
	g_textureBuilt = true;
}

// Builds the vertex buffer that places the icon quad at the vertical center
// of the left edge of the screen, in normalized device coordinates.
void UpdateQuadForViewport(UINT backbufferW, UINT backbufferH) {
	if (backbufferW == 0 || backbufferH == 0 || g_activeRows == 0) return;
	float quadWpx = static_cast<float>(kTexW);
	float quadHpx = static_cast<float>(kRowH * g_activeRows);
	float marginPx = 24.0f;
	float left = marginPx;
	float right = left + quadWpx;
	float top = (static_cast<float>(backbufferH) - quadHpx) * 0.5f;
	float bottom = top + quadHpx;
	float bottomV = static_cast<float>(g_activeRows) / static_cast<float>(vb_mic_overlay::kMaxSpeakers);

	auto toNdcX = [&](float px) { return (px / static_cast<float>(backbufferW)) * 2.0f - 1.0f; };
	auto toNdcY = [&](float py) { return 1.0f - (py / static_cast<float>(backbufferH)) * 2.0f; };

	Vertex verts[4] = {
		{ toNdcX(left),  toNdcY(top),    0.0f, 0.0f },
		{ toNdcX(right), toNdcY(top),    1.0f, 0.0f },
		{ toNdcX(left),  toNdcY(bottom), 0.0f, bottomV },
		{ toNdcX(right), toNdcY(bottom), 1.0f, bottomV },
	};
	D3D11_MAPPED_SUBRESOURCE mapped{};
	if (SUCCEEDED(g_context->Map(g_vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
		memcpy(mapped.pData, verts, sizeof(verts));
		g_context->Unmap(g_vb, 0);
	}
}

bool EnsureDeviceResources(IDXGISwapChain* swapChain) {
	if (g_device) return true;
	if (g_initFailed) return false;
	if (FAILED(swapChain->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&g_device)))) {
		g_initFailed = true;
		return false;
	}
	g_device->GetImmediateContext(&g_context);

	if (FAILED(g_device->CreateVertexShader(g_OverlayVS, sizeof(g_OverlayVS), nullptr, &g_vs)) ||
		FAILED(g_device->CreatePixelShader(g_OverlayPS, sizeof(g_OverlayPS), nullptr, &g_ps))) {
		g_initFailed = true;
		return false;
	}
	D3D11_INPUT_ELEMENT_DESC layoutDesc[2] = {
		{ "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
	};
	if (FAILED(g_device->CreateInputLayout(layoutDesc, 2, g_OverlayVS, sizeof(g_OverlayVS), &g_layout))) {
		g_initFailed = true;
		return false;
	}
	D3D11_BUFFER_DESC vbDesc{};
	vbDesc.ByteWidth = sizeof(Vertex) * 4;
	vbDesc.Usage = D3D11_USAGE_DYNAMIC;
	vbDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
	vbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	if (FAILED(g_device->CreateBuffer(&vbDesc, nullptr, &g_vb))) {
		g_initFailed = true;
		return false;
	}
	D3D11_SAMPLER_DESC sampDesc{};
	sampDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	sampDesc.AddressU = sampDesc.AddressV = sampDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	g_device->CreateSamplerState(&sampDesc, &g_sampler);

	D3D11_BLEND_DESC blendDesc{};
	blendDesc.RenderTarget[0].BlendEnable = TRUE;
	blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
	blendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
	blendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
	blendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
	blendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
	blendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
	blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
	g_device->CreateBlendState(&blendDesc, &g_blend);

	VB_LOG("[overlay] D3D11 resources ready");
	return true;
}

void DrawOverlay(IDXGISwapChain* swapChain) {
	if (!EnsureMicMapping()) return;

	if (!EnsureDeviceResources(swapChain)) return;
	EnsureOverlayTexture();
	if (g_activeRows == 0 || !g_srv) return;

	DXGI_SWAP_CHAIN_DESC scDesc{};
	if (FAILED(swapChain->GetDesc(&scDesc))) return;
	UpdateQuadForViewport(scDesc.BufferDesc.Width, scDesc.BufferDesc.Height);

	ID3D11Texture2D* backbuffer = nullptr;
	if (FAILED(swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&backbuffer)))) return;
	ID3D11RenderTargetView* rtv = nullptr;
	HRESULT hr = g_device->CreateRenderTargetView(backbuffer, nullptr, &rtv);
	backbuffer->Release();
	if (FAILED(hr)) return;

	// Save every D3D11 state touched below. Present can be called from an
	// engine path that continues rendering afterward; leaving even the DSV,
	// input layout, shader, or blend state changed corrupts later geometry.
	ID3D11RenderTargetView* prevRtvs[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
	ID3D11DepthStencilView* prevDsv = nullptr;
	g_context->OMGetRenderTargets(_countof(prevRtvs), prevRtvs, &prevDsv);
	D3D11_VIEWPORT prevViewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
	UINT viewportCount = _countof(prevViewports);
	g_context->RSGetViewports(&viewportCount, prevViewports);
	D3D11_PRIMITIVE_TOPOLOGY prevTopology{};
	g_context->IAGetPrimitiveTopology(&prevTopology);
	ID3D11InputLayout* prevLayout = nullptr;
	g_context->IAGetInputLayout(&prevLayout);
	ID3D11Buffer* prevVb = nullptr;
	UINT prevStride = 0, prevOffset = 0;
	g_context->IAGetVertexBuffers(0, 1, &prevVb, &prevStride, &prevOffset);
	ID3D11VertexShader* prevVs = nullptr;
	ID3D11PixelShader* prevPs = nullptr;
	g_context->VSGetShader(&prevVs, nullptr, nullptr);
	g_context->PSGetShader(&prevPs, nullptr, nullptr);
	ID3D11ShaderResourceView* prevSrv = nullptr;
	ID3D11SamplerState* prevSampler = nullptr;
	g_context->PSGetShaderResources(0, 1, &prevSrv);
	g_context->PSGetSamplers(0, 1, &prevSampler);
	ID3D11BlendState* prevBlend = nullptr;
	FLOAT prevBlendFactor[4]{};
	UINT prevSampleMask = 0;
	g_context->OMGetBlendState(&prevBlend, prevBlendFactor, &prevSampleMask);

	D3D11_VIEWPORT viewport{ 0.0f, 0.0f, static_cast<float>(scDesc.BufferDesc.Width),
		static_cast<float>(scDesc.BufferDesc.Height), 0.0f, 1.0f };
	g_context->RSSetViewports(1, &viewport);
	g_context->OMSetRenderTargets(1, &rtv, nullptr);
	g_context->OMSetBlendState(g_blend, nullptr, 0xffffffff);
	g_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	g_context->IASetInputLayout(g_layout);
	UINT stride = sizeof(Vertex), offset = 0;
	g_context->IASetVertexBuffers(0, 1, &g_vb, &stride, &offset);
	g_context->VSSetShader(g_vs, nullptr, 0);
	g_context->PSSetShader(g_ps, nullptr, 0);
	g_context->PSSetShaderResources(0, 1, &g_srv);
	g_context->PSSetSamplers(0, 1, &g_sampler);
	g_context->Draw(4, 0);

	g_context->OMSetRenderTargets(_countof(prevRtvs), prevRtvs, prevDsv);
	g_context->RSSetViewports(viewportCount, prevViewports);
	g_context->IASetPrimitiveTopology(prevTopology);
	g_context->IASetInputLayout(prevLayout);
	g_context->IASetVertexBuffers(0, 1, &prevVb, &prevStride, &prevOffset);
	g_context->VSSetShader(prevVs, nullptr, 0);
	g_context->PSSetShader(prevPs, nullptr, 0);
	g_context->PSSetShaderResources(0, 1, &prevSrv);
	g_context->PSSetSamplers(0, 1, &prevSampler);
	g_context->OMSetBlendState(prevBlend, prevBlendFactor, prevSampleMask);

	for (ID3D11RenderTargetView* view : prevRtvs) if (view) view->Release();
	if (prevDsv) prevDsv->Release();
	if (prevLayout) prevLayout->Release();
	if (prevVb) prevVb->Release();
	if (prevVs) prevVs->Release();
	if (prevPs) prevPs->Release();
	if (prevSrv) prevSrv->Release();
	if (prevSampler) prevSampler->Release();
	if (prevBlend) prevBlend->Release();
	rtv->Release();
}

HRESULT STDMETHODCALLTYPE PresentDetour(IDXGISwapChain* self, UINT syncInterval, UINT flags) {
	__try {
		RefreshRememberedLocalTeam();
		DrawOverlay(self);
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		VB_LOG("[overlay] DrawOverlay crashed, disabling");
		g_initFailed = true;
	}
	return g_origPresent(self, syncInterval, flags);
}

// Finds the real Present vtable slot by briefly creating a throwaway
// device+swapchain against a hidden window; the vtable is shared by every
// swapchain instance created by the same D3D11/DXGI DLL, including the
// game's real one, so the hook installed here fires for the game's actual
// rendering without needing to catch its specific CreateSwapChain call.
bool HookPresentViaDummySwapChain() {
	WNDCLASSEXW wc{ sizeof(wc) };
	wc.lpfnWndProc = DefWindowProcW;
	wc.hInstance = GetModuleHandleW(nullptr);
	wc.lpszClassName = L"VbOverlayDummyWnd";
	RegisterClassExW(&wc);
	HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW,
		0, 0, 16, 16, nullptr, nullptr, wc.hInstance, nullptr);
	if (!hwnd) return false;

	DXGI_SWAP_CHAIN_DESC desc{};
	desc.BufferCount = 1;
	desc.BufferDesc.Width = 16;
	desc.BufferDesc.Height = 16;
	desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	desc.OutputWindow = hwnd;
	desc.SampleDesc.Count = 1;
	desc.Windowed = TRUE;

	D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0 };
	ID3D11Device* dummyDevice = nullptr;
	ID3D11DeviceContext* dummyContext = nullptr;
	IDXGISwapChain* dummySwap = nullptr;
	HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
		levels, 1, D3D11_SDK_VERSION, &desc, &dummySwap, &dummyDevice, nullptr, &dummyContext);
	if (FAILED(hr)) {
		DestroyWindow(hwnd);
		return false;
	}

	void** vtable = *reinterpret_cast<void***>(dummySwap);
	void* presentPtr = vtable[8]; // IDXGISwapChain::Present

	dummySwap->Release();
	dummyContext->Release();
	dummyDevice->Release();
	DestroyWindow(hwnd);

	if (MH_CreateHook(presentPtr, &PresentDetour, reinterpret_cast<void**>(&g_origPresent)) != MH_OK) return false;
	if (MH_EnableHook(presentPtr) != MH_OK) return false;
	VB_LOG("[overlay] Present hook installed at %p", presentPtr);
	return true;
}

} // namespace

void VbInstallMicOverlay(void) {
	if (!HookPresentViaDummySwapChain()) {
		VB_LOG("[overlay] failed to install Present hook");
	}
	HANDLE thread = CreateThread(nullptr, 0, InstallGameStateHooksThread, nullptr, 0, nullptr);
	if (thread) CloseHandle(thread);
	else VB_LOG("[overlay] failed to start game-state hook installer");
}
