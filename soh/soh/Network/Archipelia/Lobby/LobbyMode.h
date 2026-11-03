#pragma once

// Lobby mode of the Archipelia integration: join an Archipelia lobby by its code, upload the world and the player
// YAML, wait for the host, and when the lobby starts hand the room address, slot and password to the Archipelago
// client exactly like Server mode does (ApClient::Connect). ArchipeliaService reaches this file only through
// GetStatus() and Leave(); the menu calls Start() with the lobby fields.
//
// Everything here runs on the game thread. State() and Poll() drive the network queue, and a frame hook does the same
// during play, so a screen that shows State() needs no extra pump.

#ifdef __cplusplus

#include <string>

#include "LobbySession.h"
#include "soh/Network/Archipelia/ArchipeliaService.h"

namespace Archipelia::Lobby::LobbyMode {

// Joins the lobby `code` on `address` (host[:port], ws:// and wss:// accepted) as `slot`, playing the player YAML
// `yaml`. Returns false, and LastError() says why, when the arguments or the bundled apworld are unusable.
// The apworld and its .sigstore.json bundle come from the archipelia/ folder next to the game.
bool Start(const std::string& address, const std::string& code, const std::string& slot, const std::string& yaml);

// Leaves the lobby (token dropped), and disconnects the Archipelago client if the room had been handed to it.
void Leave();

// What the screen shows. Pumps the network first.
LobbyView State();

// Pumps the network and hands a started room to the Archipelago client. Safe to call every frame.
void Poll();

// Why Start refused, else why the join failed, else empty.
std::string LastError();

// Lobby phases mapped to the service's status; after the hand-off it is the Archipelago client's status.
Status GetStatus();

} // namespace Archipelia::Lobby::LobbyMode

#endif // __cplusplus
