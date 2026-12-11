UT4 Voice Client - v31 (Vivox-Repair-v31-IdBasedMute-20261211)
================================================================

WHAT CHANGED IN v31
--------------------
Fixed: UT4's native "mute this player" (right-click a name in the
scoreboard) never actually silenced anyone. Live trace evidence showed
UT4 calls its own mute API with the target's native account ID (a long
hex string), not their display name -- but this project's mute check was
comparing that stored value against the *display name* coming over the
voice wire, so it could never match.

v31 fixes this properly:
  - Every client now also stamps its own native account ID onto outgoing
	voice packets (in addition to the display name it already sent).
  - Native in-game mute now matches primarily by account ID (the correct,
	reliable match), falling back to display-name matching only if an ID
	has not resolved yet early in a match.
  - The relay's "player connected id=X name=Y" console log is unaffected;
	this change is entirely inside the voice packet's own application
	data, not the relay's join/name tracking.

IMPORTANT: v31 changes the voice wire packet format (adds an ID field).
ALL players must update to v31 together -- a mix of v31 and older clients
(v30 and earlier) will have broken/garbled audio between the mismatched
versions. Treat this like every previous version bump: everyone updates
at the same time.

CARRIED FORWARD FROM EARLIER VERSIONS
--------------------------------------
v30: Fixed "double team switch breaks audio" -- the live, overlay-observed
local team color now always takes priority over the older log-parsed
announcer color, so a second mid-match team switch can no longer leave
stale routing in place.

v29: Fixed a latch bug where a second PlayerState assignment (team switch
or respawn) could freeze the locally-published team color on the old
team forever, silently blocking that player's audio at the relay
(fail-closed routing).

INSTALL INSTRUCTIONS (same as before)
---------------------------------------
1. Fully close UT4 (check Task Manager for UE4-Win64-Shipping.exe).
2. Extract this zip.
3. Run UT4VoiceClient-Installer.exe AS ADMINISTRATOR.
4. Select your UT4 installation root when prompted.
5. Keep your existing relay key if you already have one configured.
6. Launch UT4 ONLY via the "UT4 Voice Client" desktop shortcut (or
   Start-UT4-Voice-Client.cmd) that the installer creates -- this is what
   reapplies the required Engine.ini voice overrides before every launch.
   Launching UT4 directly from Steam/Epic/its own shortcut will not have
   a working voice session.
