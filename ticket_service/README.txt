Ticket-issuing service
=======================

What this is
------------
A small, standalone HTTPS-fronted service that lets a player get a signed
per-account relay ticket (relay/ticket.h) automatically, using the login
session they already have in the UT4 client -- no separate password or key
to type in, and no change whatsoever to UT4MasterServer.

It exposes exactly one endpoint:

	POST /enroll
	Body: {"exchange_code":"<one-time code from the game's own login session>"}
	Response: {"ticket":"<hex-encoded relay ticket>"}  (200)
		   or {"error":"..."}                           (4xx/5xx)

How a ticket gets issued, end to end
-------------------------------------
1. The player runs tools\voice_login.exe once. It performs the exact same
   public grant_type=password handshake UT4's own in-game login screen
   already performs directly against UT4MasterServer (this is documented
   in UT4MasterServer's own SessionController as how the login screen
   works when you start the game without a launcher), then mints an enrollment
   exchange code. voice_login.exe never writes the password to disk or to any
   log; it is held in memory only for the one login call.
2. That code is POSTed to this service's /enroll endpoint before any second
   code is created. UT4MasterServer allows only one active exchange code for
   an account/client, so creating the game code first would invalidate the
   enrollment code.
3. This service redeems the code with the UT4MasterServer itself
   (POST /account/api/oauth/token, grant_type=exchange_code), using the
   same public client_id/secret every installed UT4 client already uses.
   This is the master server proving the code is real and telling us
   which account it belongs to -- not something this service can forge.
4. This service calls GET /account/api/oauth/verify with the resulting
   access token to read back the verified account_id.
5. This service signs a Ticket (relay/ticket.h) naming that account_id
   and an expiry, using VIVOX_TICKET_KEY. Only the issuer and verifying relay
   hold this key; it must never reach game clients.
6. The encoded ticket is returned to the caller. Only after enrollment has
   consumed that code does voice_login.exe mint the separate game exchange
   code, then cache the ticket via relay/ticket_store.h for the relay.

Why this is safe
-----------------
* This service never asks for or sees a password.
* The exchange code is one-time-use and already tied to one account by the
  master server itself -- a caller cannot lie about whose account a code
  belongs to.
* VIVOX_TICKET_KEY is a second, independent secret from the relay's own
  VIVOX_RELAY_KEY (secure_transport.h). Neither key, if leaked, lets an
  attacker forge the other.
* The "client_basic_auth" value is not a secret: it is the UT4 game
  client's own public OAuth client_id/secret, already shipped inside the
  installed game and visible in UT4MasterServer's own wwwroot/login.htm.

Deployment
----------
Build (same pattern as the rest of relay/, no CMake project yet):

	cl /nologo /EHsc /std:c++17 main.cpp bcrypt.lib ws2_32.lib winhttp.lib /Fe:ticket_service.exe

Run with these environment variables set:

	VIVOX_TICKET_KEY        required. 64 hex characters (32 random bytes).
							 Generate once; share only with the verifying relay.
							 Never distribute this signing key to game clients.
	MASTER_SERVER_HOST       optional. Default "master-ut4.timiimit.com" --
							 this MUST be the real account/game API domain
							 (check [OnlineSubsystemMcp.AccountServiceMcp]
							 Domain= in the client's own Engine.ini), not a
							 marketing/website domain that happens to share
							 the same base name -- those can 405 every call.
	TICKET_SERVICE_BIND_ADDRESS  optional. Default "127.0.0.1".
	TICKET_SERVICE_PORT      optional. Default 8743.
	TICKET_TTL_SECONDS       optional. Default 21600 (6 hours).
	UT4_CLIENT_BASIC_AUTH    optional override for the public client Basic
							 auth header value documented above.

This service listens in plain HTTP on a loopback address by default. Put a
TLS-terminating reverse proxy in front of it before exposing it to anything
outside the host it runs on -- exchange codes and tickets both cross this
wire and deserve the same transport protection the relay itself gets.

Files
-----
text_util.h           Minimal hex encode/decode and flat-JSON string field
					   helpers. Not a general JSON parser -- documented
					   limitations are deliberate; this service's bodies
					   never need more than one flat string field.
master_client.h        MasterClient interface so enroll.h is unit-testable
					   without any network access.
winhttp_master_client.h WinHTTP-based MasterClient implementation; the only
					   piece of this service that actually talks to the
					   internet.
enroll.h               Core, network-free logic: exchange code in, signed
					   ticket out, or a clear failure reason.
config.h               Loads VIVOX_TICKET_KEY and the other settings above
					   from the environment.
winhttp_request.h      Shared, free-function WinHTTP request helper (TLS
					   GET/POST, url_encode, widen_utf8) used by both
					   winhttp_master_client.h and tools\voice_login.cpp,
					   so the two don't each reimplement WinHTTP plumbing.
main.cpp                Minimal blocking Winsock HTTP server wiring the
					   above together; not part of voicebypass.vcxproj's
					   build (same convention as relay/server.cpp -- built
					   and run standalone).
text_util_test.cpp, enroll_test.cpp
					   Standalone cl.exe-buildable regression tests, listed
					   in voicebypass.vcxproj as None items for IDE
					   navigation only.

The game-side (really: player-side) half of this flow
-------------------------------------------------------
tools\voice_login.cpp is a standalone CLI tool (built the same way as this
service -- see its header comment for the exact cl.exe command) that a
player runs once:

	set VIVOX_TICKET_HOST=<host where this service is reachable>
	set VIVOX_TICKET_PORT=443          (optional, default 443)
	voice_login.exe

It prompts for the player's UT4 username and password (password input is
not echoed to the console), logs in, enrolls a ticket with this service,
and saves it via relay/ticket_store.h -- the same local, DPAPI-encrypted
cache stub_sdk/audio_bridge.h already auto-loads on every connection
attempt. No other change is required: once the ticket file exists, the
voice client picks it up automatically the next time it connects, with no
relaunch of UT4 required if it's already running and reconnecting on its
own. There is deliberately no in-process hook into the game and no change
to UT4MasterServer -- this tool only ever calls the same public endpoints
the game's own login screen already calls.

voice_login.exe saves the game's own, still-unused, second exchange code with
CurrentUser DPAPI. The "UT4 Voice Client" shortcut invokes voice_login.exe with
--launch-game, which decrypts that one-time code, passes it through the documented
"-AUTH_LOGIN=unused -AUTH_PASSWORD=<code> -AUTH_TYPE=exchangecode" flow, and
deletes it after UT4 starts. Later launches use UT4's remembered master-server
session. This game login remains separate from voice-ticket enrollment.

Automatic deployment
--------------------
Use dist\UT4VoiceServer-Automatic\Install-VoiceServer.ps1 on the existing
VPS. This replaces the separate manual-key relay installation. It generates
and preserves separate transport/signing keys, starts both services and
Caddy, and verifies HTTPS using an expected 400 response to an empty request.
Only inbound TCP 443 and 52020 are needed in the Contabo firewall; Caddy
uses the TLS-ALPN challenge on 443, not the HTTP challenge on 80.
When VIVOX_RELAY_KEY is configured, a successful /enroll response additionally
contains relay_key (64 hex characters). It is returned only after master
account verification, never on an error response. The updated voice_login
requires it and saves it to a CurrentUser-DPAPI cache, not a plaintext key
or user-entered environment variable. The updated SDK loads that cache;
the relay additionally requires a valid signed ticket before channel join.
Legacy deployments with no VIVOX_RELAY_KEY still issue ticket-only responses,
but cannot be used with the new automatic client. Update both sides together.
