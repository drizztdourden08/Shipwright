#pragma once

#ifdef __cplusplus

namespace Archipelia {

// Archipelia lobby mode of the Archipelia page, in the two columns it is drawn in. Both are meant to be called from a
// WIDGET_CUSTOM function every frame; the Connect part first (it reads the lobby state for the frame).
// Column "Connect": the connection fields (DrawLobbyConnect), then Join lobby and Leave lobby. Joining sends the player
// YAML of the Archipelago options column.
void DrawLobbyJoin();
// Column "Session": the step strip, the status header, the Room block once the host started the room, the Archipelago
// connection to that room (Disconnect room), the seed step, the progress log and the Hints / Console / Status overlay
// buttons. When the host starts the room, LobbyMode hands it to the Archipelago client and this shows that connection.
void DrawLobbySession();

} // namespace Archipelia

#endif // __cplusplus
