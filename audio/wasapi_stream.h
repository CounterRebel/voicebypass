#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace voice_audio {

namespace wasapi_detail {

template <class T>
void release(T*& value) {
	if (value) {
		value->Release();
		value = nullptr;
	}
}

inline std::string hresultError(const char* operation, HRESULT result) {
	char buffer[96]{};
	sprintf_s(buffer, "%s failed (HRESULT 0x%08lX)", operation, static_cast<unsigned long>(result));
	return buffer;
}

inline WAVEFORMATEX voiceFormat() {
	WAVEFORMATEX format{};
	format.wFormatTag = WAVE_FORMAT_PCM;
	format.nChannels = 1;
	format.nSamplesPerSec = 48000;
	format.wBitsPerSample = 16;
	format.nBlockAlign = static_cast<WORD>(format.nChannels * format.wBitsPerSample / 8);
	format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
	return format;
}

} // namespace wasapi_detail

class WasapiCapture {
public:
	WasapiCapture() = default;
	WasapiCapture(const WasapiCapture&) = delete;
	WasapiCapture& operator=(const WasapiCapture&) = delete;
	~WasapiCapture() { close(); }

	bool initialize(std::string& error) {
		if (client_) { error = "capture stream is already initialized"; return false; }
		IMMDeviceEnumerator* enumerator = nullptr;
		IMMDevice* device = nullptr;
		HRESULT result = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
			__uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator));
		if (SUCCEEDED(result)) result = enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &device);
		if (SUCCEEDED(result)) result = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
			reinterpret_cast<void**>(&client_));
		wasapi_detail::release(device);
		wasapi_detail::release(enumerator);
		if (FAILED(result)) { close(); error = wasapi_detail::hresultError("capture endpoint activation", result); return false; }

		format_ = wasapi_detail::voiceFormat();
		event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
		if (!event_) { close(); error = "capture event creation failed"; return false; }
		constexpr REFERENCE_TIME bufferDuration = 1000000;
		result = client_->Initialize(AUDCLNT_SHAREMODE_SHARED,
			AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
			AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
			bufferDuration, 0, &format_, nullptr);
		if (SUCCEEDED(result)) result = client_->SetEventHandle(event_);
		if (SUCCEEDED(result)) result = client_->GetService(__uuidof(IAudioCaptureClient),
			reinterpret_cast<void**>(&capture_));
		if (FAILED(result)) { close(); error = wasapi_detail::hresultError("capture stream initialization", result); return false; }
		return true;
	}

	bool start(std::string& error) {
		if (!client_ || !capture_) { error = "capture stream is not initialized"; return false; }
		if (started_) { error = "capture stream is already started"; return false; }
		HRESULT result = client_->Start();
		if (FAILED(result)) { error = wasapi_detail::hresultError("capture start", result); return false; }
		started_ = true;
		return true;
	}

	bool read(std::vector<std::int16_t>& samples, std::string& error) {
		if (!started_) { error = "capture stream is not started"; return false; }
		std::vector<std::int16_t> output;
		UINT32 packetFrames = 0;
		HRESULT result = capture_->GetNextPacketSize(&packetFrames);
		while (SUCCEEDED(result) && packetFrames != 0) {
			BYTE* data = nullptr;
			UINT32 frames = 0;
			DWORD flags = 0;
			result = capture_->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
			if (FAILED(result)) break;
			const std::size_t previous = output.size();
			output.resize(previous + frames);
			if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0) {
				std::memset(output.data() + previous, 0, frames * sizeof(std::int16_t));
			} else {
				std::memcpy(output.data() + previous, data, frames * sizeof(std::int16_t));
			}
			result = capture_->ReleaseBuffer(frames);
			if (SUCCEEDED(result)) result = capture_->GetNextPacketSize(&packetFrames);
		}
		if (FAILED(result)) { error = wasapi_detail::hresultError("capture read", result); return false; }
		samples = std::move(output);
		return true;
	}

	HANDLE eventHandle() const { return event_; }

	void close() {
		if (client_ && started_) client_->Stop();
		started_ = false;
		wasapi_detail::release(capture_);
		wasapi_detail::release(client_);
		if (event_) CloseHandle(event_);
		event_ = nullptr;
	}

private:
	WAVEFORMATEX format_{};
	IAudioClient* client_ = nullptr;
	IAudioCaptureClient* capture_ = nullptr;
	HANDLE event_ = nullptr;
	bool started_ = false;
};

class WasapiRender {
public:
	WasapiRender() = default;
	WasapiRender(const WasapiRender&) = delete;
	WasapiRender& operator=(const WasapiRender&) = delete;
	~WasapiRender() { close(); }

	bool initialize(std::string& error) {
		if (client_) { error = "render stream is already initialized"; return false; }
		IMMDeviceEnumerator* enumerator = nullptr;
		IMMDevice* device = nullptr;
		HRESULT result = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
			__uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator));
		if (SUCCEEDED(result)) result = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
		if (SUCCEEDED(result)) result = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
			reinterpret_cast<void**>(&client_));
		wasapi_detail::release(device);
		wasapi_detail::release(enumerator);
		if (FAILED(result)) { close(); error = wasapi_detail::hresultError("render endpoint activation", result); return false; }

		format_ = wasapi_detail::voiceFormat();
		event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
		if (!event_) { close(); error = "render event creation failed"; return false; }
		constexpr REFERENCE_TIME bufferDuration = 1000000;
		result = client_->Initialize(AUDCLNT_SHAREMODE_SHARED,
			AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
			AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
			bufferDuration, 0, &format_, nullptr);
		if (SUCCEEDED(result)) result = client_->SetEventHandle(event_);
		if (SUCCEEDED(result)) result = client_->GetBufferSize(&bufferFrames_);
		if (SUCCEEDED(result)) result = client_->GetService(__uuidof(IAudioRenderClient),
			reinterpret_cast<void**>(&render_));
		if (FAILED(result)) { close(); error = wasapi_detail::hresultError("render stream initialization", result); return false; }
		return true;
	}

	bool start(std::string& error) {
		if (!client_ || !render_) { error = "render stream is not initialized"; return false; }
		if (started_) { error = "render stream is already started"; return false; }
		BYTE* buffer = nullptr;
		HRESULT result = render_->GetBuffer(bufferFrames_, &buffer);
		if (SUCCEEDED(result)) result = render_->ReleaseBuffer(bufferFrames_, AUDCLNT_BUFFERFLAGS_SILENT);
		if (SUCCEEDED(result)) result = client_->Start();
		if (FAILED(result)) { error = wasapi_detail::hresultError("render start", result); return false; }
		started_ = true;
		return true;
	}

	bool write(const std::vector<std::int16_t>& samples, std::string& error) {
		if (!started_) { error = "render stream is not started"; return false; }
		if (samples.empty()) return true;
		UINT32 padding = 0;
		HRESULT result = client_->GetCurrentPadding(&padding);
		if (FAILED(result)) { error = wasapi_detail::hresultError("render padding query", result); return false; }
		const UINT32 available = bufferFrames_ - padding;
		if (samples.size() > available) { error = "render buffer does not have enough space"; return false; }
		BYTE* buffer = nullptr;
		result = render_->GetBuffer(static_cast<UINT32>(samples.size()), &buffer);
		if (SUCCEEDED(result)) {
			std::memcpy(buffer, samples.data(), samples.size() * sizeof(std::int16_t));
			result = render_->ReleaseBuffer(static_cast<UINT32>(samples.size()), 0);
		}
		if (FAILED(result)) { error = wasapi_detail::hresultError("render write", result); return false; }
		return true;
	}

	UINT32 availableFrames(std::string& error) const {
		if (!started_) { error = "render stream is not started"; return 0; }
		UINT32 padding = 0;
		HRESULT result = client_->GetCurrentPadding(&padding);
		if (FAILED(result)) { error = wasapi_detail::hresultError("render padding query", result); return 0; }
		return bufferFrames_ - padding;
	}

	HANDLE eventHandle() const { return event_; }

	void close() {
		if (client_ && started_) client_->Stop();
		started_ = false;
		wasapi_detail::release(render_);
		wasapi_detail::release(client_);
		if (event_) CloseHandle(event_);
		event_ = nullptr;
		bufferFrames_ = 0;
	}

private:
	WAVEFORMATEX format_{};
	IAudioClient* client_ = nullptr;
	IAudioRenderClient* render_ = nullptr;
	HANDLE event_ = nullptr;
	UINT32 bufferFrames_ = 0;
	bool started_ = false;
};

} // namespace voice_audio
