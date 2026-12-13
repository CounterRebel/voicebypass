Experimental relay routing core
===============================

routing.h contains an in-memory routing component, not a relay server. It
keeps one case-sensitive channel per nonzero client ID and returns the other
members of that channel as recipients. It enforces a 64-client limit, channel
names of 1-64 ASCII letters, digits, underscores or hyphens, and payload
lengths of 1-1200 bytes. These limits are provisional internal choices, not a
Vivox or Opus specification.

framing.h is a bounded stream-frame codec. Each frame has a 2-byte big-endian
body length, a one-byte type, and a payload. Application payloads remain
limited to 1200 bytes. The decoder permits the additional sequence, encrypted
type, and authentication-tag bytes used by secure transport envelopes. It
accepts fragmented or adjacent frames and remains failed after an invalid
length, so the caller must close that connection.

protocol.h handles five provisional frame types: 1 joins using the channel
bytes, 2 leaves with an empty payload, 3 sends 1-1192 opaque audio bytes, 4
publishes the client's current team color, and 5 publishes the client's
current display name. Join,
leave and errors receive type 0x80 with two payload bytes: the original command
and status (0 success, 1 invalid client, 2 invalid channel, 3 capacity, 4 not
joined, 5 invalid payload, 6 unknown command). Valid audio and team-color
updates have no reply. Audio produces one type-0x81 delivery per eligible
member, containing an 8-byte big-endian sender ID followed by the unchanged
audio bytes. Versioned VBV1 audio also carries the sender's current team color.
Yellow is free-for-all and reaches every member of the match room. Red/blue
voice reaches only recipients that explicitly published the same color;
unknown team state fails closed so unresolved replication cannot leak voice to
an opponent. Packet metadata refreshes the sender's color for mid-match team
switches without changing relay channels. Type 0x82 contains exactly the
8-byte big-endian ID of a sender who
left, changed channels, or disconnected; it is sent to the other members of
their former channel after previously queued audio. A same-channel join or
failed command sends no departure. This is a protocol change: old clients
reject 0x82 and must be updated together with the server. The processor uses
the caller-supplied ID, not any client-claimed identity. A transport must
encode deliveries, handle write failures and deliver disconnect outcomes to
release membership. A never-joined or already-left connection yields
not_joined from disconnect. The application protocol is carried only after
secure transport authentication succeeds.

server.h and server.cpp provide an experimental Windows TCP server. The
library overload taking only a port remains bound to IPv4 loopback
(127.0.0.1); the three-argument overload accepts an explicit IPv4 bind address.
It assigns connection IDs, processes frames and removes disconnected members.
After authentication, clients publish their UT4 display names; the server
writes timestamped lines such as `[2026-12-13 14:30:25.417] relay: player connected
id=12 account=<32-hex-ID> name=PlayerTwo` and
`[2026-12-13 14:35:10.902] relay: player disconnected id=12` to stdout (and
therefore to the installer's `C:\\ProgramData\\UT4VoiceRelay\\relay.log`).
It permits at most FD_SETSIZE - 1 connections (63 with the default Windows
setting), including idle or unjoined clients, and limits each pending output
queue to 32768 bytes. Invalid frames and slow clients are disconnected.
Before processing application frames, the server requires mutual challenge
authentication with a 256-bit pre-shared key from VIVOX_RELAY_KEY. Traffic is
then protected with direction-specific AES-256-GCM keys, monotonically
increasing sequence numbers, tamper detection, and replay rejection. There is
still no idle timeout. Restrict the port with the host firewall. Server calls
must be serialized.

ticket.h defines a per-account authentication ticket that is independent of
the shared transport key: a 57-byte structure of version, 16-byte account ID,
8-byte big-endian expiry (Unix seconds), and a 32-byte HMAC-SHA-256 signature
over the preceding bytes, keyed by a separate ticket-signing key. issue_ticket
mints a ticket and is meant to be called only by a trusted, separate
ticket-issuing service (not the relay or the game client) once it has
validated a player's existing UT4MasterServer login. verify_ticket checks the
length, version, signature (constant-time compare) and expiry, returning the
embedded account ID on success; the caller supplies the current Unix time so
verification stays deterministic and testable. protocol::Processor has an
opt-in constructor overload that takes a ticket-signing key (and optionally an
injectable clock); when used, every client must send a type-6 auth_ticket
frame with a valid, unexpired ticket before join/leave/audio/set_color/
set_name are accepted, otherwise the reply carries the new status 7
(unauthenticated). The published display name remains diagnostic client
input, not an identity proof, even when ticket authentication is enabled.
The default (no-argument) Processor constructor keeps the prior,
unauthenticated behavior unchanged. Environment-based Server startup now
uses VIVOX_TICKET_KEY, when set, to enable this enforcement; malformed keys
fail startup. Explicit-key starts retain legacy behavior for existing tests.

Use dist\UT4VoiceServer-Automatic\Install-VoiceServer.ps1 for deployment.
It generates two independent keys without prompts, shares the signing key
only between issuer and verifier, and starts both services plus Caddy.
After successful HTTPS enrollment, voice_login saves the transport key in a
CurrentUser-DPAPI file, relay-ticket.bin.transport-key. The client loads it
before a legacy environment key, then still presents its signed account
ticket. A shared transport credential alone does not permit a channel join.

client.h provides an experimental nonblocking Windows frame transport. Call
connect_loopback with a nonzero port for local testing, or connect with an
explicit IPv4 host and port for a remote relay, then tick until state() is
connected; success from connect/connect_loopback only starts the connection,
it does not guarantee that it succeeded. Enqueue frames only after connecting,
continue calling tick to send and receive, and pop received frames.
The caller interprets protocol replies and must not treat enqueue as an
acknowledgement. Both pending output and completed incoming frames are limited
to 32768 encoded bytes. A full output queue rejects the new frame without
closing; an input overflow or transport error closes the connection and
reports an error. Close and transport errors discard all queued data and reset
the decoder; invalid tick arguments leave the connection unchanged. Calls must
be serialized. The transport performs PSK authentication and authenticated encryption. The
caller still implements connection timeout, retry, protocol state, and audio
processing. Link Ws2_32.lib and Bcrypt.lib when using this header.

session.h builds an experimental protocol session on that transport. Join and
leave are asynchronous: only their successful replies update channel(), and
one membership command may be pending at a time. A failed channel change
preserves the previous channel. Audio sending is blocked during membership
changes; successful audio sends have no acknowledgement. send_ticket presents
a relay/ticket.h-encoded ticket (see ticket_store.h for the local cache that
usually supplies it); it is fire-and-forget like set_color/set_name, is not
gated by a pending membership command, and works unchanged whether or not the
connected relay has ticket authentication enabled -- a relay without it just
replies unknown_command, which is ignored like any other diagnostic reply.
next_event returns reply events (including asynchronous audio errors and
auth_ticket replies), audio events with a server-assigned sender ID and
opaque bytes, or sender_departed events. A reply's status may be the new
unauthenticated (7) value from an authenticated relay; for join/leave it is
handled exactly like any other non-ok status (the previous channel is
preserved), and for auth_ticket it is passed straight through as the only
way a caller observes whether a presented ticket was accepted. Process
events in order and release that sender's decoder on departure. Clear all
decoders when the local session changes channel, leaves, loses membership, or
disconnects. In-flight audio may still arrive while a join or leave is pending;
deliveries carry no channel identifier. Drain events regularly: state changes
happen when replies are consumed, and
undrained input remains subject to the transport queue limit. Malformed or
unexpected protocol frames close and reset the session with an error. On a
transport failure or close, membership and pending state are discarded. The
caller must serialize calls and handle timeouts, retries and all error events.
Session traffic is authenticated and encrypted by Client; Session itself is
not an audio codec. The separate audio\README.txt describes the codec path.

ticket_store.h caches one encoded ticket (relay/ticket.h) at
%LOCALAPPDATA%\UT4VoiceRelay\relay-ticket.bin, encrypted at rest with
CurrentUser-scoped Windows DPAPI (CryptProtectData/CryptUnprotectData) so a
ticket copied off the machine, or read by another Windows account on the
same machine, cannot be decrypted. save/load/clear all accept an optional
explicit path for testing; load fails closed (ticket file not found/
CryptUnprotectData failed) rather than ever returning tampered or
foreign-user bytes. This header only protects a ticket at rest between runs;
it has no opinion on how a ticket was obtained -- that is the separate
ticket-issuing service's job. Link Crypt32.lib when using this header.
stub_sdk/audio_bridge.h loads a cached ticket and calls send_ticket right
after reaching the connected state and before join, best-effort: a missing
or unloadable cache simply means nothing is sent, and the connection attempt
is not affected either way.

Build from the workspace root in an x64 MSVC developer command prompt:

  cl /nologo /W4 /WX /EHsc /std:c++17 relay\server.cpp /Fe:relay\relay_server.exe /Fo:relay\server.obj
  set VIVOX_RELAY_KEY=<64 hexadecimal characters>
  relay\relay_server.exe 52020

For remote clients, bind to all IPv4 interfaces and keep the port restricted
in Windows Firewall:

  set VIVOX_RELAY_KEY=<the same 64-character key>
  relay\relay_server.exe 52020 0.0.0.0

The replacement DLL uses VIVOX_RELAY_HOST (default 127.0.0.1),
VIVOX_RELAY_PORT (default 52020), and the required VIVOX_RELAY_KEY to select
and authenticate the relay endpoint.

The optional port defaults to 0, which asks Windows for an available port. The
server prints its chosen port and runs until stopped with Ctrl+C. It refuses
to start without a valid 256-bit key. The binary links Ws2_32 and Bcrypt
through source pragmas.

Run the isolated tests from an x64 MSVC developer command prompt:

  cl /nologo /W4 /WX /EHsc /std:c++17 relay\routing_test.cpp /Fe:relay\routing_test.exe /Fo:relay\routing_test.obj
  relay\routing_test.exe
  cl /nologo /W4 /WX /EHsc /std:c++17 relay\framing_test.cpp /Fe:relay\framing_test.exe /Fo:relay\framing_test.obj
  relay\framing_test.exe
  cl /nologo /W4 /WX /EHsc /std:c++17 relay\protocol_test.cpp /Fe:relay\protocol_test.exe /Fo:relay\protocol_test.obj
  relay\protocol_test.exe
  cl /nologo /W4 /WX /EHsc /std:c++17 relay\secure_transport_test.cpp /Fe:relay\secure_transport_test.exe /Fo:relay\secure_transport_test.obj
  relay\secure_transport_test.exe
  cl /nologo /W4 /WX /EHsc /std:c++17 relay\secure_integration_test.cpp /Fe:relay\secure_integration_test.exe /Fo:relay\secure_integration_test.obj
  relay\secure_integration_test.exe
  cl /nologo /W4 /WX /EHsc /std:c++17 relay\ticket_test.cpp /Fe:relay\ticket_test.exe /Fo:relay\ticket_test.obj
  relay\ticket_test.exe
  cl /nologo /W4 /WX /EHsc /std:c++17 relay\protocol_auth_test.cpp /Fe:relay\protocol_auth_test.exe /Fo:relay\protocol_auth_test.obj
  relay\protocol_auth_test.exe
  cl /nologo /W4 /WX /EHsc /std:c++17 relay\ticket_store_test.cpp /Fe:relay\ticket_store_test.exe /Fo:relay\ticket_store_test.obj
  relay\ticket_store_test.exe

The stub_sdk CMake build also registers all five of these tests with CTest
(vivox_secure_transport_test, vivox_secure_integration_test, vivox_ticket_test,
vivox_protocol_auth_test, vivox_ticket_store_test).
