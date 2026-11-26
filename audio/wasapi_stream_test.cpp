#include "wasapi_stream.h"

#include <cstdio>
#include <string>
#include <vector>

int main() {
	HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	if (FAILED(com) && com != RPC_E_CHANGED_MODE) {
		std::fprintf(stderr, "CoInitializeEx failed (HRESULT 0x%08lX)\n", static_cast<unsigned long>(com));
		return 1;
	}

	std::string error;
	voice_audio::WasapiCapture capture;
	voice_audio::WasapiRender render;
	bool ok = capture.initialize(error) && render.initialize(error) &&
		capture.start(error) && render.start(error);
	std::size_t captured = 0;
	std::size_t rendered = 0;
	for (int i = 0; ok && i < 100; ++i) {
		HANDLE events[] = {capture.eventHandle(), render.eventHandle()};
		DWORD wait = WaitForMultipleObjects(2, events, FALSE, 100);
		if (wait == WAIT_OBJECT_0) {
			std::vector<std::int16_t> samples;
			ok = capture.read(samples, error);
			captured += samples.size();
		} else if (wait == WAIT_OBJECT_0 + 1) {
			const UINT32 available = render.availableFrames(error);
			if (!error.empty()) ok = false;
			if (ok && available != 0) {
				std::vector<std::int16_t> silence(available, 0);
				ok = render.write(silence, error);
				rendered += silence.size();
			}
		} else if (wait == WAIT_TIMEOUT) {
			error = "WASAPI event wait timed out";
			ok = false;
		} else {
			error = "WASAPI event wait failed";
			ok = false;
		}
	}

	render.close();
	capture.close();
	if (SUCCEEDED(com)) CoUninitialize();
	if (!ok || captured == 0 || rendered == 0) {
		if (error.empty()) error = "WASAPI stream produced no capture or render frames";
		std::fprintf(stderr, "FAIL: %s (captured=%zu rendered=%zu)\n", error.c_str(), captured, rendered);
		return 1;
	}
	std::printf("PASS: opened real shared-mode capture/render streams (captured=%zu rendered=%zu)\n",
		captured, rendered);
	return 0;
}
