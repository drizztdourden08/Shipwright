#pragma once

#ifdef __cplusplus

namespace Archipelia {

// Archipelia: the page of the Archipelia tab in lobby mode. A step strip (Options, Join, Host approval, Ready, Room)
// that follows the lobby phase, the status header, the fields (server, lobby code, display name, slot name), the Join,
// Leave lobby and Edit options buttons, and a progress log. Joining sends the player YAML of the current Options page.
// When the host starts the room, LobbyMode hands it to the Archipelago client and the panel shows that connection.
// Meant to be called from a WIDGET_CUSTOM function every frame.
void DrawLobbyPanel();

} // namespace Archipelia

#endif // __cplusplus
