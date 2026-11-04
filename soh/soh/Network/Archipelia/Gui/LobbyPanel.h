#pragma once

#ifdef __cplusplus

namespace Archipelia {

// Archipelia lobby mode of the Archipelia page, in the three places the page draws it. All are meant to be called
// from the page every frame; the config rows first (they read the lobby state for the frame).
// Left panel: Lobby on, Connection and Name (DrawLobbyConnect's rows, locked while a lobby session runs).
void DrawLobbyConfig();
// The big container: the lobbies of the servers around (Auto) or the host, port and lobby code (Manual), and the lobby
// that was picked. Once a lobby session runs it shows the session instead: the step strip, the session values, the
// Room block once the host started the room, the Archipelago connection to that room (Disconnect room), the seed
// step and the progress log.
void DrawLobbyPane();
// The line under the container: the status of the join on the left, Join lobby (Leave lobby while a session runs) on
// the right. Joining sends the player YAML of the Archipelago options section.
void DrawLobbyAction();
// True while the host's room is started or its Archipelago connection is still open (the Hints / Console / Status
// overlay buttons are shown then).
bool LobbyInRoom();

} // namespace Archipelia

#endif // __cplusplus
