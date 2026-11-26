// Read-only WASAPI device inventory plus format negotiation; no stream is ever
// Initialize()d or Start()ed, so no audio is captured or played by this probe.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define INITGUID
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <propkey.h>
#include <propsys.h>
#include <Functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>
#include <cstdio>
#include <cwchar>
#include <cstring>
#include <string>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "propsys.lib")

namespace {
using Microsoft::WRL::ComPtr;

bool propName(IMMDevice* device, const PROPERTYKEY& key, std::wstring& name) {
	if (!device) return false;
	ComPtr<IPropertyStore> store;
	if (FAILED(device->OpenPropertyStore(STGM_READ, &store))) return false;
	PROPVARIANT value;
	PropVariantInit(&value);
	HRESULT hr = store->GetValue(key, &value);
	if (SUCCEEDED(hr) && value.vt == VT_LPWSTR && value.pwszVal) name = value.pwszVal;
	PropVariantClear(&value);
	return SUCCEEDED(hr) && !name.empty();
}

bool propFormat(IMMDevice* device, WAVEFORMATEX& format) {
	if (!device) return false;
	ComPtr<IPropertyStore> store;
	if (FAILED(device->OpenPropertyStore(STGM_READ, &store))) return false;
	PROPVARIANT value;
	PropVariantInit(&value);
	HRESULT hr = store->GetValue(PKEY_AudioEngine_DeviceFormat, &value);
	bool valid = SUCCEEDED(hr) && value.vt == VT_BLOB && value.blob.pBlobData &&
		value.blob.cbSize >= sizeof(WAVEFORMATEX);
	if (valid) {
		std::memcpy(&format, value.blob.pBlobData, sizeof(WAVEFORMATEX));
	}
	PropVariantClear(&value);
	return valid;
}

bool propFormFactor(IMMDevice* device, EndpointFormFactor& factor) {
	if (!device) return false;
	ComPtr<IPropertyStore> store;
	if (FAILED(device->OpenPropertyStore(STGM_READ, &store))) return false;
	PROPVARIANT value;
	PropVariantInit(&value);
	HRESULT hr = store->GetValue(PKEY_AudioEndpoint_FormFactor, &value);
	bool valid = SUCCEEDED(hr) && value.vt == VT_UI4;
	if (valid) factor = static_cast<EndpointFormFactor>(value.uintVal);
	PropVariantClear(&value);
	return valid;
}

void printFormat(const wchar_t* label, const WAVEFORMATEX& format) {
	std::wprintf(L"      %s: tag=0x%04X channels=%u rate=%lu bits=%u block=%u byte-rate=%lu\n",
		label, format.wFormatTag, format.nChannels, format.nSamplesPerSec,
		format.wBitsPerSample, format.nBlockAlign, format.nAvgBytesPerSec);
}

// Activates IAudioClient and queries its shared-mode mix format plus whether a
// 48 kHz mono 16-bit PCM format (the voice pipeline's native codec format) is
// accepted, either directly or via a suggested closest match. This never calls
// IAudioClient::Initialize or Start, so no stream is opened and no audio is
// captured or rendered.
void probeFormatNegotiation(IMMDevice* device) {
	if (!device) return;
	ComPtr<IAudioClient> client;
	HRESULT hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client);
	if (FAILED(hr)) {
		std::wprintf(L"      IAudioClient activation failed: 0x%08X\n", static_cast<unsigned>(hr));
		return;
	}
	WAVEFORMATEX* mixFormat = nullptr;
	hr = client->GetMixFormat(&mixFormat);
	if (SUCCEEDED(hr) && mixFormat) {
		printFormat(L"shared-mode mix format", *mixFormat);
	} else {
		std::wprintf(L"      GetMixFormat failed: 0x%08X\n", static_cast<unsigned>(hr));
	}
	if (mixFormat) CoTaskMemFree(mixFormat);

	WAVEFORMATEX candidate{};
	candidate.wFormatTag = WAVE_FORMAT_PCM;
	candidate.nChannels = 1;
	candidate.nSamplesPerSec = 48000;
	candidate.wBitsPerSample = 16;
	candidate.nBlockAlign = static_cast<WORD>(candidate.nChannels * candidate.wBitsPerSample / 8);
	candidate.nAvgBytesPerSec = candidate.nSamplesPerSec * candidate.nBlockAlign;
	WAVEFORMATEX* closest = nullptr;
	hr = client->IsFormatSupported(AUDCLNT_SHAREMODE_SHARED, &candidate, &closest);
	if (hr == S_OK) {
		std::wprintf(L"      48kHz mono 16-bit PCM: directly supported in shared mode\n");
	} else if (hr == S_FALSE && closest) {
		printFormat(L"48kHz mono 16-bit PCM not supported; closest match", *closest);
	} else {
		std::wprintf(L"      IsFormatSupported(48kHz mono 16-bit PCM): 0x%08X (unsupported, no match offered)\n",
			static_cast<unsigned>(hr));
	}
	if (closest) CoTaskMemFree(closest);
}

HRESULT probeDirection(EDataFlow direction, const wchar_t* label) {
	ComPtr<IMMDeviceEnumerator> enumerator;
	HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
		__uuidof(IMMDeviceEnumerator), &enumerator);
	if (FAILED(hr)) {
		std::fwprintf(stderr, L"%s: MMDeviceEnumerator failed: 0x%08X\n", label, static_cast<unsigned>(hr));
		return hr;
	}

	std::wstring defaultId;
	ComPtr<IMMDevice> defaultDevice;
	if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(direction, eConsole, &defaultDevice))) {
		LPWSTR id = nullptr;
		if (SUCCEEDED(defaultDevice->GetId(&id)) && id) {
			defaultId = id;
			CoTaskMemFree(id);
		}
	}

	ComPtr<IMMDeviceCollection> devices;
	hr = enumerator->EnumAudioEndpoints(direction, DEVICE_STATE_ACTIVE, &devices);
	if (FAILED(hr)) {
		std::fwprintf(stderr, L"%s: enumeration failed: 0x%08X\n", label, static_cast<unsigned>(hr));
		return hr;
	}
	UINT count = 0;
	hr = devices->GetCount(&count);
	if (FAILED(hr)) {
		std::fwprintf(stderr, L"%s: count failed: 0x%08X\n", label, static_cast<unsigned>(hr));
		return hr;
	}
	std::wprintf(L"%s devices: %u active\n", label, count);
	for (UINT i = 0; i < count; ++i) {
		ComPtr<IMMDevice> device;
		if (FAILED(devices->Item(i, &device))) continue;
		LPWSTR id = nullptr;
		std::wstring name, description;
		bool gotId = SUCCEEDED(device->GetId(&id)) && id != nullptr;
		std::wstring idText = gotId ? id : L"<no-id>";
		propName(device.Get(), PKEY_Device_FriendlyName, name);
		propName(device.Get(), PKEY_Device_DeviceDesc, description);
		if (name.empty()) name = description.empty() ? L"<unnamed>" : description;
		bool isDefault = gotId && idText == defaultId;
		std::wprintf(L"  [%u] %s%s\n", i, name.c_str(), isDefault ? L" (default)" : L"");
		std::wprintf(L"      id: %s\n", idText.c_str());
		EndpointFormFactor factor = RemoteNetworkDevice;
		if (propFormFactor(device.Get(), factor))
			std::wprintf(L"      form factor: %u\n", static_cast<unsigned>(factor));
		if (isDefault) {
			WAVEFORMATEX format{};
			if (propFormat(device.Get(), format)) {
				printFormat(L"stored format", format);
			} else {
				std::wprintf(L"      stored format: unavailable\n");
			}
			probeFormatNegotiation(device.Get());
		}
		if (gotId) CoTaskMemFree(id);
	}
	return S_OK;
}
}

int wmain() {
	HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	if (FAILED(hr)) {
		std::fwprintf(stderr, L"CoInitializeEx failed: 0x%08X\n", static_cast<unsigned>(hr));
		return 1;
	}
	HRESULT render = probeDirection(eRender, L"Render");
	HRESULT capture = probeDirection(eCapture, L"Capture");
	CoUninitialize();
	std::wprintf(L"Probe complete: no WASAPI streams were opened.\n");
	return FAILED(render) || FAILED(capture) ? 1 : 0;
}
