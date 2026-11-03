#pragma once

#ifdef __cplusplus

#include <string>

#include "soh/Network/Archipelia/Lobby/LobbySession.h"

namespace Archipelia {

// The values of the running lobby session as read-only rows (they replace the input boxes while a session is
// active). An empty display name shows as "same as the slot name".
void DrawSessionValues(const std::string& server, const std::string& code, const std::string& displayName,
                       const std::string& slotName);

// The Room block of a started lobby: room address, seed, slot, and how many players play which games. What the
// Archipelago client has not received yet shows as "waiting for room data".
void DrawRoomSummary(const Lobby::LobbyView& view);

} // namespace Archipelia

#endif
