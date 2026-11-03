#pragma once

// Player-facing texts for every error the lobby and the Archipelago room can give: one sentence that says what went
// wrong, then what to do. One table (ErrorTexts.cpp) serves the Lobby panel progress log and the Server panel status.
// A code this table does not know falls back to the server's own message. No ImGui in here.

#ifdef __cplusplus

#include <string>
#include <vector>

#include "soh/Network/Archipelia/Lobby/LobbySession.h"

namespace Archipelia {

// A lobby-protocol error code (README "Errors") or one of this client's own codes (Lobby::Problem), as a sentence plus
// what to do. Details the server sent (the message, the slot, the field, retryAfter, the lobby's Archipelago version)
// are added where they help; an unknown code gives the server's message, or the bare code when it sent none.
std::string LobbyErrorText(const Lobby::Problem& problem);

// An Archipelago ConnectionRefused reason (InvalidSlot, InvalidGame, SlotAlreadyTaken, IncompatibleVersion,
// InvalidPassword, InvalidItemsHandling) as a sentence plus what to do. An unknown reason is returned as it is.
std::string ApRefusalText(const std::string& code);

// "The server refused the slot: ..." for the reasons of one refusal.
std::string ApRefusalsText(const std::vector<std::string>& codes);

} // namespace Archipelia

#endif // __cplusplus
