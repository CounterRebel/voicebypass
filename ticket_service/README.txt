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
1. The player is already logged into UT4 (OnlineSubsystemMcp's existing
   session). Something inside the game process calls the game's own,
   already-compiled FOnlineIdentityMcp::GenerateExchangeCode() and gets
   back a one-time exchange code -- the same mechanism the game already
   uses for dedicated-server launches. The player's password is never
   touched by anything in this project.
2. That code is POSTed to this service's /enroll endpoint.
3. This service redeems the code with the UT4MasterServer itself
   (POST /account/api/oauth/token, grant_type=exchange_code), using the
   same public client_id/secret every installed UT4 client already uses.
   This is the master server proving the code is real and telling us
   which account it belongs to -- not something this service can forge.
4. This service calls GET /account/api/oauth/verify with the resulting
   access token to read back the verified account_id.
5. This service signs a Ticket (relay/ticket.h) naming that account_id
   and an expiry, using VIVOX_TICKET_KEY -- a secret that lives only here,
   never in the relay and never in the game client/plugin.
6. The encoded ticket is returned to the caller, which is expected to
   cache it via relay/ticket_store.h and send it to the relay with
   Session::send_ticket() right after connecting.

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
							 Generate once, store only where this service
							 runs. Never set this anywhere the relay or the
							 game client can read it.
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
main.cpp                Minimal blocking Winsock HTTP server wiring the
					   above together; not part of voicebypass.vcxproj's
					   build (same convention as relay/server.cpp -- built
					   and run standalone).
text_util_test.cpp, enroll_test.cpp
					   Standalone cl.exe-buildable regression tests, listed
					   in voicebypass.vcxproj as None items for IDE
					   navigation only.

Not yet implemented
--------------------
The game-side half of this flow (calling/hooking FOnlineIdentityMcp::
GenerateExchangeCode from inside the plugin, and a WinHTTP client in the
plugin that POSTs the resulting code to this service and saves the
returned ticket via relay/ticket_store.h) does not exist yet. This service
can already be exercised directly, e.g. with a code obtained via the
existing in-game "-AUTH_TYPE=exchangecode" launch flow, while that
automation is built.
