#pragma once

#ifdef __cplusplus

#include <string>

namespace Archipelia {

// "Find lobbies on this network" and the list it finds (UDP beacons of Archipelia servers, Lobby/LobbyDiscovery.h).
// Returns true on the frame the player picks a server, with its address in *address. The beacon advertises no lobby
// code, so the code is still typed by the player.
bool DrawLobbyDiscovery(bool disabled, std::string* address);

} // namespace Archipelia

#endif // __cplusplus
