UT4 VOICE CLIENT v28
=====================

Fixes in v28:
- Team switching: team updates are latched to your actual local PlayerState;
  replicated PlayerStates from other players can no longer flip your color.
- Mute: VIVOX_FORCE_OPEN_MIC no longer disables real mute clicks. It ignores
  only UT4's stale initial startup mute, then honors later mute/unmute requests.

Install:
1. Close UT4 completely.
2. Extract this ZIP.
3. Run UT4VoiceClient-Installer.exe as Administrator.
4. Enter the correct UT4 root containing both Engine and UnrealTournament.
   Default: C:\Program Files\UnrealTournament
5. Use the existing relay key. Do not generate a new key.

All players should use v28. The VPS should run relay v23.
Build: Client-v28-TeamLatch-MuteFix-20261210
