UT4 VOICE CLIENT v29
=====================

Fix in v29:
- Team switching: the local-team latch previously locked onto the FIRST
  PlayerState seen for your local player and then refused to update from it
  again, so switching teams (or a mid-match respawn that replaces your
  PlayerState) silently froze your published color on the OLD team. The
  relay fail-closed team routing then kept routing your voice as if you were
  still on the old team, which looked like "no one can hear anyone" after a
  team switch. The latch now accepts a new PlayerState for the SAME local
  player and updates to the new team immediately.

Carried over from v28:
- Team color updates are still rejected if they come from another player's
  replicated PlayerState (prevents other players' team changes from
  flipping your own color).
- Mute: VIVOX_FORCE_OPEN_MIC no longer disables real mute clicks. It ignores
  only UT4's stale initial startup mute, then honors later mute/unmute
  requests.

Install:
1. Close UT4 completely.
2. Extract this ZIP.
3. Run UT4VoiceClient-Installer.exe as Administrator.
4. Enter the correct UT4 root containing both Engine and UnrealTournament.
   Default: C:\Program Files\UnrealTournament
5. Use the existing relay key. Do not generate a new key.

All players should use v29. The VPS should run relay v23 (unchanged).

Testing after install, in a live match:
1. Switch teams (or join a team game) and confirm your team color in
   VoiceBypass.log changes to the new team promptly ("local team assignment
   team=... color=...").
2. Confirm you can hear teammates and they can hear you after the switch.
3. Mute/unmute another player and confirm it takes effect.

Build: Client-v29-TeamLatchSwitchFix-20261210
