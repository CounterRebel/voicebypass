Isolated Opus experiment
========================

codec.h wraps an Opus encoder and decoder for 48 kHz, mono, signed 16-bit PCM
in exactly 20 ms (960-sample) blocks. Encoded packets are capped at the relay's
1192-byte audio limit. The decoder rejects packets that are not mono or not
20 ms. Calls report errors and preserve output on failure. An encoder and each
decoder retain codec history: use one decoder per sender and serialize access.

decoder_bank.h associates decoder history with a nonzero relay sender ID. It
allows up to Routing::max_clients (64) distinct senders, rejects new senders
when full, and keeps existing senders usable. Invalid packets discard the
sender's history and report an error; invalid first packets do not consume a
slot. The caller must serialize calls and process session events in order:
remove a sender when a sender_departed event arrives; clear all decoders when
the local session successfully changes channel or leaves, loses membership,
disconnects, or resets. The relay queues departure after earlier audio from
that sender for recipients in the old channel. IDs are connection-scoped and
must not be trusted across server restarts. The bank does not consume events
automatically, and a full bank reports an error.

mixer.h combines up to 64 already-aligned 20 ms mono PCM frames. It sums in
32-bit integers, then clamps the final sum to signed 16-bit range; zero inputs
produce silence, and invalid inputs leave output unchanged. It applies no
volume control, normalization, limiting, clock synchronization, buffering or
scheduling. Loud overlapping speakers may clip. The caller must select one
frame per speaker for each playback interval; mixing arrival order alone does
not establish timing. This helper is not yet connected to a playback device.

playout_queue.h provides a provisional per-sender FIFO of decoded frames. It
holds at most four frames per sender and 64 active senders; overflow rejects
the newest frame with an error and does not change existing data. The caller
must serialize access and call render once per 20 ms playback interval; each
call consumes at most one frame per sender, mixes available frames and emits
silence for missing speakers. Empty sender queues are removed. A departure can
remove a sender's queued audio; clear buffered audio on local channel changes,
membership loss, disconnect or reset. The caller decides whether to discard or
finish queued audio on departure. This is not a jitter buffer: there are no
media timestamps, sequence numbers, prebuffering, drift correction, loss
concealment, or timing guarantees. Arrival FIFO alone cannot synchronize
speakers, detect late audio or make a realtime playback path reliable.

receiver.h connects session events, per-sender Opus decoders and the playout
queue. Pass every event in order to handle(), along with session.channel()
observed immediately after next_event(); the caller must still inspect reply
statuses. A channel change clears old decoder and queued audio; departure drops
that sender's decoder and any buffered audio. Reset on session close, transport
failure, or protocol error, since no event is guaranteed in those cases. A
malformed audio packet clears the affected sender's history and queued audio.
On queue overflow the frame was already decoded and is dropped: report the
error and do not retry that packet, or the decoder history will advance twice.
The caller must serialize calls and supply the 20 ms render clock. A false
handle result must be handled; this layer does not close the session itself.

stub_receiver.h adapts the isolated stub's test-only FIFO to Receiver using supplied
pop and generation callbacks. next() requires the acknowledged nonempty channel,
consumes one record, and preserves its output on empty or error; render() checks the
media generation before playing. Both reset receiver state when the generation changes.
The caller must serialize all bridge and adapter operations, keep the DLL loaded, stop
using the adapter before unloading it, and check errors. On a dequeue error or malformed
record it clears receiver state but does not close the bridge. A decoding or playout
error consumes the packet; do not retry it. Metrics reflect the last synchronized
operation. This adapter does not provide SDK integration, capture, or device playback.

capture.h provides a device-independent capture queue for 48 kHz, mono 16-bit
PCM. push() accepts arbitrary chunk sizes up to 15360 samples and retains up to
959 pending samples, then emits complete 960-sample 20 ms frames. Oversized
chunks are rejected without changing existing capture state. It holds at most eight completed
frames. Overflow clears pending partial data, preserves completed frames, and
reports an error; it does not return a frame to the caller. pop() and
encode_next() consume frames once, so encode failures must not be retried from
this queue or duplicate packets will not be produced. clear() discards partial
and complete capture data. This has no sample resampling, gain, mute, echo
cancellation, voice activity detection, microphone enumeration or WASAPI code.
A real capture callback must later supply PCM and preserve the chosen frame clock.

clock.h provides a caller-advanced 20 ms render clock. advance() consumes at
most one playout frame, emits 960 silence samples when no audio is queued, and
counts intervals and elapsed PCM samples. It creates no OS timer and performs
no drift correction or pacing. The caller must call advance exactly once per
20 ms interval and supply a real wall-clock source in a future playback path.
clock_test.cpp verifies silence, FIFO consumption, overflow treatment and reset.

wasapi_probe.cpp is a read-only Windows endpoint inventory plus read-only format
negotiation. It uses MMDeviceEnumerator and IPropertyStore to list active render/
capture devices, mark the console default, print endpoint IDs and friendly names,
and read stored PKEY_AudioEngine_DeviceFormat/PKEY_AudioEndpoint_FormFactor
properties. For each direction's default device it additionally activates
IAudioClient and calls GetMixFormat (the shared-mode mix format WASAPI actually
uses) and IsFormatSupported(AUDCLNT_SHAREMODE_SHARED, ...) against a candidate
48 kHz mono 16-bit PCM format -- the voice pipeline's exact Opus-native format
from codec.h. It never calls IAudioClient::Initialize or Start, so no stream is
opened and no audio is captured, rendered, or state-changed on any device. It is
intentionally separate from codec tests and the running UT4 process.
Previously observed stored default capture metadata reported 48 kHz, mono,
16-bit extensible format and render metadata reported 48 kHz, 8-channel, 16-bit
extensible format. The extensible subtype was not parsed, so these observations
alone do not establish PCM. On this workstation's current default devices (a
Logitech G733 headset for both capture and render), IsFormatSupported reported
48 kHz mono 16-bit PCM as directly supported in shared mode for both directions,
even though their GetMixFormat results differ (32-bit samples, and 8 channels
for the render device) -- shared-mode WASAPI performs the sample-format and
channel conversion internally, so this is evidence the candidate format can be
fed/read directly without this replacement doing its own resampling on this
hardware, not proof that holds for all devices. Stored properties and a single
IsFormatSupported result do not prove exclusive-mode behavior, device
availability at stream-open time, or buffer/latency behavior.

wasapi_stream.h is the first real device backend. It opens the default console
capture and render endpoints in shared mode, requests the voice pipeline's
48 kHz mono signed-16-bit format with Windows' shared-mode format conversion,
and exposes event-driven capture reads and render writes. It owns and stops its
IAudioClient streams and reports HRESULT failures explicitly. Calls must remain
on a COM-initialized thread and be serialized. wasapi_stream_test.cpp opens and
starts both real streams, drains microphone packets, writes silence to the
render endpoint, and verifies that both directions transfer frames. Because it
uses real hardware, it is built but intentionally not registered with CTest;
run it manually before live integration. This backend still needs to be joined
to the Opus/relay runtime inside the Vivox replacement DLL.

codec_test.cpp synthesizes audio; it does not open a microphone or speaker. It
encodes frames, routes them through two local relay sessions, decodes and
renders them and checks signal correlation after allowing for codec delay.
decoder_bank_test.cpp checks independent histories, invalid packets, reset and
capacity. mixer_test.cpp checks sample boundaries and two decoded streams;
playout_queue_test.cpp checks FIFO, mixing, bounds and cleanup. receiver_test.cpp
checks receiver lifecycle, errors and overflow continuity. capture_test.cpp
checks arbitrary chunk splitting, input and queue bounds, Opus encoding and loopback send.
pipeline_test.cpp sends split synthetic PCM in both directions through capture,
Opus, the loopback relay, receive and playout; it checks waveform correlation,
departure cleanup and subsequent channel isolation. stub_pipeline_test.cpp loads
the separately built isolated stub DLL, passes encoded audio through its test-only
relay exports in both directions, decodes outside the DLL and checks waveform
correlation, buffered-audio cleanup on sender departure, and a decoder/playout
reset after an explicit bridge close signals a new media generation. It uses the
adapter for normal receive and departure handling; stub_receiver_test.cpp separately
checks resets and error cases with deterministic callbacks. Callers must synchronize
the generation after each tick, including failures, before draining or rendering;
the adapter does so at next() and render(). See stub_sdk\README.txt. This is a
caller-pumped test harness, not a real-time audio implementation inside the SDK stub.
This is a
prototype, not integrated with UT4. There is no capture, device playback,
adaptive jitter buffer, packet loss concealment, authentication, or deployment.
The local relay protocol is provisional and has no format negotiation; all
participants in this experiment must agree on this format.

The standalone CMake project downloads upstream libopus 1.5.2 from Xiph and
verifies the archive SHA-256. It is built locally under audio\build; libopus has
its own BSD-style license included in that downloaded source (COPYING). Nothing
is installed or copied to the game. From an x64 MSVC developer command prompt
with CMake on PATH, run from the workspace root:

  cmake -S audio -B audio\build -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Release
  cmake --build audio\build
  ctest --test-dir audio\build --output-on-failure

The cross-project stub test is opt-in. First build the isolated stub using its
README instructions, then configure the audio build with the absolute path to that
stub (not a UT4 DLL), build the test and run it:

  cmake -S audio -B audio\build -DSTUB_SDK_TEST_DLL=C:\Users\habib\voicebypass\stub_sdk\build\vivoxsdk_x64.dll
  cmake --build audio\build --target stub_pipeline_test
  ctest --test-dir audio\build -R "^stub_pipeline_test$" --output-on-failure

The path is cached by CMake; use -DSTUB_SDK_TEST_DLL= to disable registration.
The initial configure requires Internet access unless the pinned source is
already available via the CMake FetchContent cache. A separate NMake build is
intentional: do not build the existing game proxy or its deployment step.
