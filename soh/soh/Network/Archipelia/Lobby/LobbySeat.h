#pragma once

// The saved seat: the member token the lobby gave us, kept in CVars (LobbyCVars.h) so a restart can resume it
// (hello.resume). The token is bound to the address and the lobby code it was issued for, so a changed address or code
// never sends it somewhere else. It is a secret: never logged or shown. Game thread only.

#ifdef __cplusplus

#include <string>

namespace Archipelia::Lobby::Seat {

struct SavedSeat {
    std::string token;
    std::string memberId;
    std::string address;
    std::string code; // normalized
};

// The seat saved for this address and (normalized) code, else one with an empty token.
SavedSeat Matching(const std::string& address, const std::string& normalizedCode);

// Writes the seat when it differs from what was last written (or read by Remember).
void Save(const std::string& token, const std::string& memberId, const std::string& address,
          const std::string& normalizedCode);

// Tells Save what a started session already holds, so that it writes only on a change.
void Remember(const std::string& token, const std::string& memberId);

// Deletes the saved seat, if there is one.
void Forget();

} // namespace Archipelia::Lobby::Seat

#endif // __cplusplus
