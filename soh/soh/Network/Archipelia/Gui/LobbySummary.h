#pragma once

#ifdef __cplusplus

#include <string>

#include "soh/Network/Archipelia/Lobby/LobbySession.h"

namespace Archipelia {

// What the session part of the page (Host approval, Ready, Playing; Playing in server mode) shows about where it is.
struct ServerInfo {
    bool lobbyMode = false;  // adds the Lobby and Room address rows
    std::string server;      // the lobby server (lobby mode) or the Archipelago server (server mode)
    std::string lobby;       // the lobby code, or the name of the lobby picked from the list
    std::string name;        // the player / slot name
    std::string roomAddress; // lobby mode: the room the host started; empty = not known yet
};

// "Server information": server, lobby, name, room address, seed and slot. What the Archipelago client has not received
// yet shows as "waiting for room data".
void DrawServerInformation(const ServerInfo& info);

// "Players": in the room the players with their game; before it (lobby mode, `view` given) our own slots with their
// approval state and how many other members are approved.
void DrawPlayerList(const Lobby::LobbyView* view);

} // namespace Archipelia

#endif
