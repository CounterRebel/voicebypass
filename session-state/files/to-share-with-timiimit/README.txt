UT4 voice chat patch - install instructions
============================================

What this is: a replacement for UT4's dead Vivox voice chat module.
This file is how to install and test the patch itself.

Contents of this folder:
- vivoxsdk_x64.dll             - replacement voice module, goes on
                                  BOTH your computer and mine
- relay_server.exe             - small relay program, runs on ONE
                                  computer only (whichever of us hosts)

This replaces UT4's Vivox voice module with a private version that
routes voice through a relay program instead of Vivox's dead service.
Both players need the same DLL. Only one side runs relay_server.exe.

------------------------------------------------------------------------
STEP 1: Decide who hosts the relay
------------------------------------------------------------------------
Pick one of us to be the host. Only the host runs relay_server.exe.
The other person (client) just needs the host's IP address. If you
want to be the host, skip to Step 2a. If I'm hosting, skip to Step 2b.

------------------------------------------------------------------------
STEP 2a: If you are the host - run the relay
------------------------------------------------------------------------
  1. Open PowerShell or Command Prompt in this folder.
  2. Run:
       relay_server.exe 52020 0.0.0.0
  3. Set the relay key before starting it. In PowerShell, run:
       $env:VIVOX_RELAY_KEY = "<64-character-hex-key>"
     The key must be shared only with the authorized players.
  4. Leave this window open the whole time we're testing. It should
     print that the encrypted relay is listening and that PSK authentication
     is required.
  5. If Windows Firewall asks to allow it, click Allow (Private is
     enough on the same network; allow Public too if we're connecting
     over the internet).
  6. Tell me your IP address (see Step 3 below) so I can connect.

------------------------------------------------------------------------
STEP 2b: If I am the host
------------------------------------------------------------------------
  Just wait for me to send you my IP address, then continue to Step 4.
  You don't need to run relay_server.exe yourself.

------------------------------------------------------------------------
STEP 3: Find the host's IP address
------------------------------------------------------------------------
Same WiFi/home network (simplest - try this first):
  On the host's PC, run in PowerShell:
       ipconfig
  Look for "IPv4 Address" under the active adapter (e.g. 192.168.x.x).
  Both of us use this address.

Different locations over the internet (needs router setup on the
host's side):
  1. The host's router must forward TCP port 52020 to the host PC's
     local IP (search "port forwarding" + your router's brand/model).
  2. The client then uses the host's public IP instead (search "what
     is my ip" on the host's computer to find it).
  3. The relay program requires the pre-shared key before it accepts
     clients, and encrypts the traffic after authentication. Keep the key
     private and do not post it publicly.

------------------------------------------------------------------------
STEP 4: Install the DLL (BOTH computers)
------------------------------------------------------------------------
Close UT4 first - it must not be running. Then replace this file:

  C:\Program Files\UnrealTournament\UnrealTournament\Plugins\NotForLicensees\Vivox\Binaries\Win64\vivoxsdk_x64.dll

with the vivoxsdk_x64.dll from this folder. BACK UP THE ORIGINAL FILE
FIRST - just copy it somewhere safe (e.g. rename your copy of it to
vivoxsdk_x64.dll.bak) so you can restore it afterward.

------------------------------------------------------------------------
STEP 5: Set the relay address (BOTH computers)
------------------------------------------------------------------------
Before launching UT4, set these in the same PowerShell/Command Prompt
window you'll launch the game from:

  $env:VIVOX_RELAY_HOST = "<host's IP address from Step 3>"
  $env:VIVOX_RELAY_PORT = "52020"

Then launch UT4 from that same window. (If you normally launch UT4
from a shortcut instead, set these as permanent Windows environment
variables via System Properties > Environment Variables, then restart
the launcher.)

If you are the host, set VIVOX_RELAY_HOST to 127.0.0.1 on your own
machine (you talk to your own relay over loopback) - only the client
side needs the host's real IP.

------------------------------------------------------------------------
STEP 6: Play
------------------------------------------------------------------------
Join the same match. Use push-to-talk (or open mic) as normal. If it's
working, we should hear each other through the relay.

------------------------------------------------------------------------
Afterward: restore the original DLL
------------------------------------------------------------------------
Close UT4 on both machines, then put your original
vivoxsdk_x64.dll.bak back in place of the replacement, so the game is
back to its normal state.

------------------------------------------------------------------------
Security and troubleshooting
------------------------------------------------------------------------
- Authentication is built into relay_server.exe. It requires the configured
  256-bit pre-shared key before accepting a client.
- After authentication, relay traffic is encrypted and tamper-protected
  with AES-256-GCM. Do not share the key publicly.
- If voice doesn't come through, double-check: relay_server.exe is still
  running and printed its encrypted-listening line, the firewall allowed it,
  the host and client use the same key, both VIVOX_RELAY_HOST values are
  correct, and both machines used the exact DLL from this folder (not a
  stale copy).

Questions - just reply back to me on discord or WhatsApp at +1-304-838-8882
