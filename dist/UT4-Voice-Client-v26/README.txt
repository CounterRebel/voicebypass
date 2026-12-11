UT4 VOICE CLIENT v26 - FIXES VOICE/COLOR DROPPING MID-MATCH
==========================================================

CRITICAL FIX: v21-v24 could silently go completely silent mid-match (no one
could hear anyone, and your own team-color badge stopped showing). This
happened when the game logged a transient "unassigned team" event after your
real color had already been detected (e.g. on respawn or a mid-match travel
line) - that transient event was wrongly wiping out your already-known color,
and the relay refuses to deliver audio at all for an unknown-color sender.
v26 keeps the already-detected color unless you actually change
match/server, so this can no longer get stuck silent for the rest of a match.

1. Close UT4 and extract this ZIP.
2. Run UT4VoiceClient-Installer.exe as Administrator.
3. The installer will ALWAYS ask for the UT4 install root before copying files.
   - Press Enter for: C:\Program Files\UnrealTournament
   - Or enter another root, for example: D:\Games\UnrealTournament
4. Paste the 64-character relay key or the full path to relay-key.txt.

The selected UT4 root must contain both Engine and UnrealTournament folders.

Build: Vivox-Repair-v26-PlayerNameRelayRoster-20261210
