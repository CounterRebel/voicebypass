UT4 VOICE CLIENT v30
=====================

Fix in v30:
- Double team switch: the live local PlayerState team color now overrides
  stale announcer/log color data. Previously the log parser could remember the
  first team forever; after a second switch the relay received the old color,
  routed voice to the wrong team, and audio appeared broken.
- Stale shared team state is cleared when a new game overlay instance starts,
  preventing the previous UT4 process from supplying an old team before the
  current match assigns one.

Carried over:
- Local team updates are accepted only from the local player's PlayerState.
- Mute support and native game mute-list publishing from v28/v29.

Install:
1. Close UT4 completely.
2. Extract this ZIP.
3. Run UT4VoiceClient-Installer.exe as Administrator.
4. Select the UT4 root containing both Engine and UnrealTournament.
5. Keep the existing relay key; do not generate a new one.
6. Launch UT4 using the installed UT4 Voice Client shortcut/launcher.

All players should use v30. The VPS remains on relay v23.

Test:
- Switch teams twice.
- Confirm VoiceBypass.log shows the current local team.
- Confirm the second switch does not stop voice routing.

Build: Client-v30-LiveTeamColorPriority-20261211
