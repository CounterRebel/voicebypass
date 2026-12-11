UT4 VOICE RELAY SERVER v22 - TEAM ROUTING REPAIR
=================================================

1. Extract this entire ZIP on the Windows relay server/VPS.
2. Right-click UT4VoiceRelay-Server-Installer.exe and choose Run as administrator.
3. If an existing key is already installed by this installer, it is preserved.
4. Otherwise enter the existing 64-character relay key used by all clients.
   Leave it blank only when deliberately creating a completely new key.
5. The installer creates/updates and starts the scheduled task named:
   UT4 Voice Relay

Installed locations:
- Relay program: C:\Program Files\UT4VoiceRelay\relay_server.exe
- Relay key: C:\ProgramData\UT4VoiceRelay\relay-key.txt
- Relay log: C:\ProgramData\UT4VoiceRelay\relay.log

The server listens on TCP port 52020. Ensure the VPS firewall allows inbound
TCP 52020. Every player must use the matching client v22 package and the exact
same relay key.

Build identity shown by the installer:
Relay-Repair-v22-TeamMute-20261210
