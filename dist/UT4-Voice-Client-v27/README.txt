UT4 VOICE CLIENT v27 - FIXES TEAM COLOR STUCK AT UNKNOWN (255)
================================================================

CRITICAL FIX: v26 and earlier could report your own team as "unknown" (255)
even after you had actually joined a team, because the team-change hook was
reading replicated PlayerState data from OTHER players, not reliably just
your own. The relay refuses to deliver voice at all for an unknown-team
sender (fail-closed, to stop team voice ever leaking to the wrong side), so
this made it look like "no sound at all."

v27 only accepts team updates from the PlayerState actually owned by your own
UUTLocalPlayer object (verified via the native mute-list hook), and ignores
stale/previous-match team data when you join a new match. This should fix
both "no one can hear me/the other team" and "no color badge shown."

1. Close UT4 and extract this ZIP.
2. Run UT4VoiceClient-Installer.exe as Administrator.
3. The installer will ALWAYS ask for the UT4 install root before copying files.
   - Press Enter for: C:\Program Files\UnrealTournament
   - Or enter another root, for example: D:\Games\UnrealTournament
4. Paste the 64-character relay key or the full path to relay-key.txt.

The selected UT4 root must contain both Engine and UnrealTournament folders.

Build: Vivox-Repair-v27-LocalTeamOwnerFix-20261210
