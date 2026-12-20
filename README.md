# UT4 Community Convergence Launcher

UT4 Community Convergence Launcher is an unofficial community launcher and
voice-chat replacement for Unreal Tournament 4. It is not affiliated with or
endorsed by Epic Games, Unreal Tournament, or Vivox. UT4 still loads the normal
Vivox plugin interface, but the replacement SDK DLL routes voice through our own
relay instead of the discontinued Vivox service.

## Current status

The project has reached a working local-test stage and the latest pass includes
several critical usability fixes:

- The replacement `vivoxsdk_x64.dll` builds and loads in the UT4 Vivox plugin
  path.
- Push-to-talk behavior has been corrected so the mic is not forced open and the
  client honors the actual PTT state.
- Match-room and team-color routing logic is in place so voice is properly
  scoped for the active game mode.
- In-game per-player mute is supported through the Vivox-compatible request
  path; the participant-mute request now succeeds and suppresses only that
  player's playback locally.
- The relay supports channel membership, voice routing, participant departure
  handling, and authenticated session lifecycle management.
- The relay client and server perform mutual authentication with a 256-bit
  pre-shared key.
- Relay traffic is encrypted and tamper-protected with AES-256-GCM.
- Each direction uses separate keys and strictly increasing sequence numbers.
  Replayed or out-of-order frames are rejected.
- Audio capture, Opus encoding/decoding, playback, and relay integration have
  been tested through the project test targets.
- The security unit tests and socket integration tests pass.
- Separate player and relay-host packages are available under
  `session-state/files/`.
- A relay host with a directly reachable TCP port is live and has been
  verified reachable for client testing.
- The client now renews both the game login and the voice relay ticket on
  every launch, fixing a bug where voice chat silently stopped working once
  the relay ticket expired (roughly every 6 hours).
- The client installer package can now update itself automatically: it
  checks for new signed releases on launch, verifies a code-signed manifest
  and per-file hashes before installing, and rolls back cleanly if anything
  fails. Saved account credentials are preserved across updates, and updates
  never touch files while UT4 is running. See
  `voicebypass-installer`'s README for player-facing details.

This is still an experimental project. It has been tested locally, but it has
not yet completed a broad public multiplayer test.

## Repository layout

- `stub_sdk/` - replacement Vivox-compatible DLL and SDK-facing behavior
- `relay/` - authenticated and encrypted voice relay
- `audio/` - capture, Opus codec, buffering, mixing, and playback code
- `abi-tests/` - ABI and layout investigation tools
- `session-state/files/gamer-client-package/` - player installation package
- `session-state/files/master-server-package/` - relay-host installation package
- `session-state/files/UT4-Voice-Client.zip` - packaged player files
- `session-state/files/UT4-Voice-Master-Server.zip` - packaged relay-host files

The detailed installation instructions are in the package `README.txt` files.

## Security model

The relay does not accept application traffic until the client and server have
completed a challenge-response handshake using `VIVOX_RELAY_KEY`. After that,
all relay frames use AES-256-GCM with direction-specific keys, authenticated
metadata, sequence numbers, tamper detection, and replay rejection.

The relay key is a shared secret for the test group. It is not a UT4 account
password and must not be committed to source control, posted publicly, or sent
through an unsecured channel. If the key is exposed, generate a new one and
restart the relay and all clients.

## Building

Use an x64 Visual Studio developer command prompt on Windows.

Build the main workspace:

```powershell
msbuild voicebypass.sln /p:Configuration=Release /p:Platform=x64
```

The relay and SDK test targets are also configured through CMake in
`stub_sdk/CMakeLists.txt`. The security tests can be run with:

```powershell
ctest --test-dir stub_sdk/build-audio --output-on-failure
```

The exact CMake build directory may differ depending on the selected audio
configuration. See `relay/README.txt` and `stub_sdk/README.txt` for individual
build and test commands.

## What still needs to be done

1. **Real two-player live voice verification**
   A live end-to-end launch (ticket renewal, relay connection, game start) has
   been confirmed for a single client. A real two-player (or more) in-match
   voice test — PTT, per-player mute, and room/team scoping between separate
   accounts — is still outstanding.

2. **Master-server/admin review**
   Timiimit or another administrator of the UT4 master-server infrastructure
   needs to review the project and decide whether a relay can run on suitable
   reachable infrastructure. The relay is a separate process; it does not
   need to be embedded in the master-server web application.

3. **Wider multiplayer testing**
   Test several players at once, different network types, firewall setups,
   reconnects, key failures, channel changes, device selection, push-to-talk,
   and long-running sessions.

4. **Further support hardening**
   Automatic update delivery, credential renewal, and install/update
   rollback are now implemented (see `voicebypass-installer` README). Still
   needed: deeper diagnostics, recovery after relay failure, and a key
   rotation procedure for `VIVOX_RELAY_KEY`.

5. **Production decisions**
   Before public release, decide who operates the relay, how access is granted,
   how abuse is handled, and whether the project remains closed or opens
   selected components.

## Contributing and access

The source is currently closed while the implementation is being stabilized.
People who want to help test or improve the system should contact the project
author directly on Discord. Access can be provided to collaborators on a
case-by-case basis.

## Important note

This project is independent work and is not an official Epic Games or Vivox
release. It is intended to restore a practical voice-chat option for the UT4
community while the original service is unavailable.
