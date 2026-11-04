#pragma once

#ifdef __cplusplus

namespace Archipelia {

// Archipelia lobby mode of the Archipelia page, as the steps of the lobby wizard (PageSteps.h). All are meant to be
// called from the page every frame.

// 0 while no lobby session runs; else the step the session is at: 3 Host approval (joining, uploading or waiting for
// the host's approval), 4 Ready (approved, waiting for the room), 5 Playing (the room started and Archipelago is
// connected). A room kept from an earlier run counts as a session.
int LobbySessionStep();
// The last join failed (the page stays on the Join lobby step and the status line says why).
bool LobbyJoinFailed();

// Join lobby step: Lobby on, Detection and Name rows, then the inner container (the detected lobbies, or the host,
// port and lobby code), the lobby that was picked, the seat, and a saved seat that can be forgotten.
void DrawLobbyJoinStep();
// Host approval, Ready and Playing: server information, the Archipelago connection to the room, the players, the
// progress log, the Hints / Console / Status overlay buttons, and on Playing the Archipelago options read-only.
void DrawLobbySessionStep(bool playing);
// The line under the container: the whole status of the join on the left, wrapped; on the right "Next: Join lobby"
// (Options step), "Join lobby" (Join step) or the one red "Leave lobby", which also closes the Archipelago connection to
// the room. Joining sends the player YAML of the Archipelago options. `step` is the step the page shows.
void DrawLobbyAction(int step);
// True while the host's room is started or its Archipelago connection is still open.
bool LobbyInRoom();

} // namespace Archipelia

#endif // __cplusplus
