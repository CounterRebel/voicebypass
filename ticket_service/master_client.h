// Talks to the existing, unmodified UT4MasterServer on behalf of the
// ticket-issuing service. Two calls, matching the OAuth endpoints the game
// client itself already uses (see relay/ticket.h for why this is safe):
//
//   1. redeem_exchange_code: POST /account/api/oauth/token (grant_type=
//      exchange_code), authenticated with the UT4 game client's own public
//      client_id/secret (the same Basic-auth credentials baked into every
//      installed client -- not a secret this service introduces).
//   2. fetch_account_id: GET /account/api/oauth/verify with the resulting
//      Bearer access token, which returns the account_id the master server
//      itself verified the token belongs to.
//
// MasterClient is an interface so enroll.h can be unit tested without any
// network access; WinHttpMasterClient is the only implementation that
// actually talks to the internet, used solely by main.cpp.
#pragma once

#include <string>

namespace ticket_service {

class MasterClient {
public:
	virtual ~MasterClient() = default;
	virtual bool redeem_exchange_code(const std::string& exchange_code,
		std::string& access_token, std::string& error) = 0;
	virtual bool fetch_account_id(const std::string& access_token,
		std::string& account_id_hex, std::string& error) = 0;
};

} // namespace ticket_service
