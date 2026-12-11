UT4 VOICE RELAY SERVER v23 - BACKPRESSURE REPAIR
=================================================

Fixes the live failure logged as:
  relay: client output queue exceeded limit

A brief slow connection previously filled that player's outgoing queue and the
relay disconnected them, making voice work briefly and then stop. v23 drops
only the live audio packets that cannot fit during the stall, keeps the secure
session connected, and resumes delivery automatically when the socket catches
up. Encryption sequence numbers remain contiguous because capacity is checked
before encryption.

1. Extract this entire ZIP on the Windows relay server/VPS.
2. Right-click UT4VoiceRelay-Server-Installer.exe and choose Run as administrator.
3. The existing relay key is preserved automatically.
4. The installer updates and starts the scheduled task named:
   UT4 Voice Relay

Installed locations:
- Relay program: C:\Program Files\UT4VoiceRelay\relay_server.exe
- Relay key: C:\ProgramData\UT4VoiceRelay\relay-key.txt
- Relay log: C:\ProgramData\UT4VoiceRelay\relay.log

The server listens on TCP port 52020. Ensure the VPS firewall allows inbound
TCP 52020. Players should keep client v27 and the existing matching relay key.

Build identity shown by the installer:
Relay-Repair-v23-Backpressure-20261210
