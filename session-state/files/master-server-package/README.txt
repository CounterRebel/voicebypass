UT4 Voice Relay - Master Server Host Installation

This package runs the shared voice relay. It is separate from the UT4 master
server website and database, so it does not go inside the web application or
its Docker containers. Run it as its own Windows process on a reachable host.

Security
--------
The relay now requires a 256-bit pre-shared key. Client and server authenticate
each other with challenge proofs before any channel commands are accepted.
Every relay frame is protected with AES-256-GCM, separate send/receive keys,
strictly increasing sequence numbers, tamper detection, and replay rejection.

This key is not the user's UT4 account password and is not connected to the
master-server login system. Everyone allowed to use this relay receives the
same relay key.

Files
-----
relay_server.exe     Encrypted voice relay
README.txt           This guide

Requirements
------------
- Windows host with permission to run a process and open a TCP port.
- Direct IPv4 connectivity. A normal Cloudflare-proxied hostname will not
  forward this raw TCP service.
- TCP port 52020, or another selected port.

Create the relay key
--------------------
1. Open PowerShell on the relay host.
2. Run these commands once:

   $bytes = New-Object byte[] 32
   $rng = [System.Security.Cryptography.RandomNumberGenerator]::Create()
   try { $rng.GetBytes($bytes) } finally { $rng.Dispose() }
   $key = ([System.BitConverter]::ToString($bytes)).Replace('-', '').ToLowerInvariant()
   $key

3. Save the printed 64-character hexadecimal value in a password manager or
   another protected location.
4. Send it only to approved testers through a private channel.
5. Do not include it in source control, public messages, screenshots, or the
   package itself.

Install and start the relay
---------------------------
1. Create a folder such as:

   C:\UT4VoiceRelay

2. Copy relay_server.exe and README.txt into it.
3. Open PowerShell in that folder.
4. Set the key for this process, replacing the example value:

   $env:VIVOX_RELAY_KEY = "paste-the-64-character-key-here"

5. Start the relay on all IPv4 interfaces:

   .\relay_server.exe 52020 0.0.0.0

6. Keep the window open. A successful start prints:

   Encrypted relay listening on 0.0.0.0:52020 (PSK authentication required)

The server refuses to start if VIVOX_RELAY_KEY is missing, malformed, or not
exactly 64 hexadecimal characters.

Firewall and routing
--------------------
1. Allow inbound TCP port 52020 in Windows Firewall.
2. If the host is behind a router, forward TCP 52020 to this computer.
3. Give players the direct public IPv4 address, or a DNS-only hostname that
   resolves directly to it.
4. Do not use a Cloudflare-proxied hostname for this socket.
5. Limit the firewall to known source addresses when practical.

Player settings
---------------
Each player needs the patched vivoxsdk_x64.dll and these values:

  VIVOX_RELAY_HOST = relay host's reachable IPv4 address
  VIVOX_RELAY_PORT = 52020
  VIVOX_RELAY_KEY = the same 64-character relay key

The relay rejects clients with a missing or different key before they can
join a voice channel. The host's own game may use 127.0.0.1 for the address,
but it must still use the same key.

Key rotation
------------
To replace the shared key:

1. Stop relay_server.exe.
2. Generate a new key using the commands above.
3. Update VIVOX_RELAY_KEY on the server and every approved client.
4. Restart the relay and clients.

The old key stops working as soon as the relay restarts with the new one.

Stopping the relay
------------------
Press Ctrl+C in its PowerShell window. Voice sessions end immediately.

Operational notes
-----------------
- The transport is authenticated and encrypted, but one shared key means any
  holder can connect. Keep distribution limited and rotate it if leaked.
- The relay still does not identify individual UT4 accounts.
- Restricting the firewall remains useful even with encryption enabled.

