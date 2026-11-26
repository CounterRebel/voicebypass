// Real (non-test-only) audio bridge: hosts WASAPI capture/render plus Opus
// encode/decode and a loopback relay session on a dedicated worker thread.
// Unlike relay_bridge.h (consumed only by this project's own cross-DLL
// pipeline tests via the vx_stub_relay_* test exports), this header is meant
// to be driven directly from the production issue()/request-handling path so
// a live UT4 session actually moves audio. It never touches Vivox and never
// blocks its caller: start() only launches a worker thread and returns, and
// any setup failure (missing hardware, relay_server.exe not running, a
// rejected channel join) simply leaves the bridge inactive -- it cannot
// surface as a failure of the SDK response the caller is busy building.
#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "..\audio\wasapi_stream.h"
#include "..\audio\capture.h"
#include "..\audio\receiver.h"
#include "..\relay\session.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

namespace stub_sdk {

class AudioBridge {
public:
	AudioBridge() = default;
	~AudioBridge() { stop(); }
	AudioBridge(const AudioBridge&) = delete;
	AudioBridge& operator=(const AudioBridge&) = delete;

	// Optional diagnostic hook: left null by default (e.g. for the standalone
	// audio_bridge_test.cpp smoke test, which has no logger to attach). A
	// production caller (vivoxsdk_x64.cpp) can set this once to its own trace
	// sink so setup failures -- which this class deliberately swallows rather
	// than surface to the SDK response -- are still observable.
	static inline void (*log_hook)(const char*) = nullptr;

	// Launches the worker thread and returns immediately; does not wait for
	// hardware/relay setup to finish. Safe to call even if a previous bridge
	// is still running (that one is stopped first) or if STUB_REAL_AUDIO-
	// gated callers invoke it speculatively; it does nothing dangerous on
	// failure, it just leaves active() false.
	void start(const std::string& channel, std::uint16_t port) {
		start(channel, "127.0.0.1", port);
	}

	void start(const std::string& channel, const std::string& host, std::uint16_t port) {
		stop();
		if (channel.empty() || host.empty() || port == 0) return;
		channel_ = channel;
		host_ = host;
		port_ = port;
		running_.store(true);
		started_.store(false);
		thread_ = std::thread([this] { run(); });
	}

	// Joinable from any thread except the worker thread itself; blocks only
	// for the bounded time it takes the worker loop to notice running_ is
	// false (its wait timeout is 20 ms) plus device/socket teardown.
	void stop() {
		running_.store(false);
		if (thread_.joinable()) thread_.join();
		started_.store(false);
	}

	// True once capture, render, encoder and the relay join have all
	// succeeded and the pump loop is running; false before that point, after
	// a setup failure, or after stop().
	bool active() const { return started_.load() && running_.load(); }

	// Push-to-talk / mute gate: when true, captured audio is still drained
	// from WASAPI (so the capture buffer never backs up) but is not encoded
	// or sent to the relay. Safe to call from any thread at any time,
	// including while the bridge is inactive (the value just takes effect
	// once/if the pump loop is running). Does not reset on stop()/start(),
	// mirroring the real plugin's own cached mute state, which likewise
	// persists independently of session lifecycle (vivox-abi-findings.txt:
	// the plugin only issues a subtype-61 request when the requested mute
	// state differs from its last-sent one, so this flag should not be
	// clobbered by a session transition it never asked to be told about).
	void set_muted(bool muted) { muted_.store(muted); }
	bool muted() const { return muted_.load(); }

	// Diagnostic only: the most recent setup/pump failure reason, if any.
	// Safe to read from another thread only after active() is false (i.e.
	// after the worker thread has stopped writing to it).
	std::string last_error() const { return last_error_; }

private:
	void fail(const std::string& message) {
		last_error_ = message;
		running_.store(false);
		if (log_hook) log_hook(("audio-bridge: FAILED: " + message).c_str());
	}

	void run() {
		std::string error;
		voice_audio::WasapiCapture capture;
		voice_audio::WasapiRender render;
		voice_audio::Encoder encoder;
		voice_audio::CaptureAccumulator accumulator;
		voice_audio::Receiver receiver;
		voice_relay::Session session;

		HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		if (FAILED(comResult) && comResult != S_FALSE) { fail("CoInitializeEx failed"); return; }
		bool comInitialized = true;
		struct ComGuard {
			bool* owned;
			~ComGuard() { if (*owned) CoUninitialize(); }
		} comGuard{&comInitialized};

		if (!capture.initialize(error) || !capture.start(error)) { fail("capture: " + error); return; }
		if (!render.initialize(error) || !render.start(error)) { fail("render: " + error); return; }
		if (!encoder.initialize(error)) { fail("encoder: " + error); return; }
		if (!session.connect(host_, port_, error)) { fail("connect: " + error); return; }

		// connect_loopback only starts a nonblocking connect; pump tick()
		// until the handshake finishes or fails outright.
		for (int i = 0; i < 200 && running_.load() &&
			session.connection_state() == voice_relay::Client::State::connecting; ++i) {
			if (!session.tick(10, error)) { fail("connect-tick: " + error); return; }
		}
		if (session.connection_state() != voice_relay::Client::State::connected) {
			fail("connect: did not reach connected state"); return;
		}

		if (!session.join(channel_, error)) { fail("join: " + error); return; }
		for (int i = 0; i < 200 && running_.load() && session.command_pending(); ++i) {
			if (!session.tick(10, error)) { fail("join-tick: " + error); return; }
			// tick() only moves bytes; next_event() is what actually applies
			// the join reply to channel()/pending_ (see session.h). Draining
			// here is required, not optional -- without it command_pending()
			// never clears and this loop always times out.
			voice_relay::SessionEvent event;
			voice_relay::Session::EventResult result;
			while ((result = session.next_event(event, error)) == voice_relay::Session::EventResult::event) {}
			if (result == voice_relay::Session::EventResult::error) { fail("join-drain: " + error); return; }
		}
		if (session.channel() != channel_) { fail("join: relay did not confirm channel membership"); return; }

		started_.store(true);
		if (log_hook) {
			std::string ok = "audio-bridge: STARTED channel=" + channel_ + " host=" + host_ + " port=" + std::to_string(port_);
			log_hook(ok.c_str());
		}
		HANDLE handles[2] = { capture.eventHandle(), render.eventHandle() };
		// Diagnostic-only counters for the pump loop below: this path was
		// previously completely unobserved (no logging at all), so a bridge
		// that joins successfully but never actually moves audio (silent
		// capture, encode failure, or send failure) looked identical to one
		// working correctly. Logged sparingly (periodic + first-occurrence)
		// to avoid flooding the trace file from a tight 20ms poll loop.
		std::uint64_t captureEvents = 0;
		std::uint64_t samplesCaptured = 0;
		std::uint64_t packetsSent = 0;
		bool loggedFirstPacket = false;
		while (running_.load()) {
			DWORD wait = WaitForMultipleObjects(2, handles, FALSE, 20);
			if (wait == WAIT_OBJECT_0) {
				std::vector<std::int16_t> samples;
				if (!capture.read(samples, error)) {
					if (log_hook) log_hook(("audio-bridge: capture.read FAILED, pump loop exiting: " + error).c_str());
					break;
				}
				++captureEvents;
				samplesCaptured += samples.size();
				if (log_hook && (captureEvents <= 3 || captureEvents % 250 == 0)) {
					std::string msg = "audio-bridge: capture-tick #" + std::to_string(captureEvents) +
						" samples=" + std::to_string(samples.size()) +
						" totalSamples=" + std::to_string(samplesCaptured) +
						" muted=" + std::to_string(muted_.load() ? 1 : 0) +
						" packetsSent=" + std::to_string(packetsSent);
					log_hook(msg.c_str());
				}
				if (!samples.empty() && !accumulator.push(samples, error)) accumulator.clear();
				// Muted: still drain/accumulate so WASAPI's capture buffer
				// and the accumulator's frame boundary tracking never fall
				// behind, but never encode or send while muted -- this is
				// the actual push-to-talk gate.
				if (muted_.load()) {
					std::vector<std::int16_t> discard;
					while (accumulator.frame_count() > 0) {
						if (!accumulator.pop(discard, error)) break;
					}
				} else {
					std::vector<std::uint8_t> packet;
					while (accumulator.frame_count() > 0) {
						if (!accumulator.encode_next(encoder, packet, error)) {
							if (log_hook) log_hook(("audio-bridge: encode_next failed: " + error).c_str());
							break;
						}
						std::string sendError;
						// A transient send failure (e.g. output queue full) drops
						// this one frame rather than tearing down the bridge;
						// voice over an unreliable transport is expected to lose
						// occasional frames.
						bool sent = session.send_audio(packet, sendError);
						if (sent) ++packetsSent;
						if (log_hook && (!loggedFirstPacket || !sent)) {
							loggedFirstPacket = true;
							std::string msg = "audio-bridge: send_audio ok=" + std::to_string(sent ? 1 : 0) +
								" bytes=" + std::to_string(packet.size()) +
								(sent ? "" : (" error=" + sendError));
							log_hook(msg.c_str());
						}
					}
				}
			} else if (wait == WAIT_OBJECT_0 + 1) {
				std::string renderError;
				UINT32 available = render.availableFrames(renderError);
				while (available >= voice_audio::samples_per_frame) {
					std::vector<std::int16_t> pcm;
					if (!receiver.render(pcm, renderError)) break;
					if (!render.write(pcm, renderError)) break;
					available -= voice_audio::samples_per_frame;
				}
			}
			if (!session.tick(0, error)) break;
			voice_relay::SessionEvent event;
			voice_relay::Session::EventResult result;
			bool handleFailed = false;
			while ((result = session.next_event(event, error)) == voice_relay::Session::EventResult::event) {
				std::string handleError;
				if (!receiver.handle(event, session.channel(), handleError)) { handleFailed = true; break; }
			}
			if (result == voice_relay::Session::EventResult::error || handleFailed) break;
		}
		running_.store(false);
	}

	std::string channel_;
	std::string host_ = "127.0.0.1";
	std::uint16_t port_ = 0;
	std::atomic<bool> running_{false};
	std::atomic<bool> started_{false};
	std::atomic<bool> muted_{false};
	std::string last_error_;
	std::thread thread_;
};

} // namespace stub_sdk
