UT4 Voice Chat Patch - Player Installation

Every player needs this DLL, the relay server's address, port, and shared
256-bit key. The connection will fail if the key is missing or incorrect.
The key authenticates both ends and all relay traffic is encrypted with
AES-256-GCM.

Files
-----
vivoxsdk_x64.dll     Replacement voice module
README.txt           This guide

Get these details from the relay administrator
----------------------------------------------
- Relay IPv4 address
- Relay TCP port (normally 52020)
- VIVOX_RELAY_KEY (exactly 64 hexadecimal characters)

Treat the key like a password. Do not post it in a public chat, issue, or
screenshot.

Install the DLL
---------------
1. Close UT4 completely.
2. Open this game folder:

   C:\Program Files\UnrealTournament\UnrealTournament\Plugins\NotForLicensees\Vivox\Binaries\Win64

3. Back up the existing vivoxsdk_x64.dll. Rename it to:

   vivoxsdk_x64.dll.original

4. Copy this package's vivoxsdk_x64.dll into the Win64 folder.
5. Approve the administrator prompt if Windows shows one.

Set the encrypted relay connection
----------------------------------
Open PowerShell and enter the values supplied by the administrator:

  $env:VIVOX_RELAY_HOST = "203.0.113.10"
  $env:VIVOX_RELAY_PORT = "52020"
  $env:VIVOX_RELAY_KEY = "paste-the-64-character-key-here"

Keep that PowerShell window open and launch UT4 from it. All three variables
must be inherited by the game process.

For permanent settings, open Windows Environment Variables and create these
three user variables instead:

  VIVOX_RELAY_HOST
  VIVOX_RELAY_PORT
  VIVOX_RELAY_KEY

Restart the game launcher after changing permanent variables.

Test voice
----------
1. Confirm the relay administrator says the server is running.
2. Start UT4 with the three variables set.
3. Join the same match/channel as another patched player.
4. Test open mic or push-to-talk.

Troubleshooting
---------------
- "VIVOX_RELAY_KEY is not set": add the key variable before launching UT4.
- Authentication failure: the client and server keys do not match.
- Connection failure: check the IPv4 address, TCP port, firewall, and port
  forwarding.
- No other players heard: every participant must use this patched DLL and
  connect to the same relay.
- Do not use 127.0.0.1 unless the relay runs on the same computer.

Restore the original DLL
------------------------
1. Close UT4.
2. Delete the replacement vivoxsdk_x64.dll.
3. Rename vivoxsdk_x64.dll.original back to vivoxsdk_x64.dll.
4. Remove the three VIVOX_RELAY_* environment variables if they were saved
   permanently.

