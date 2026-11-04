#pragma once

#ifdef __cplusplus

namespace Archipelia {

// Archipelago server mode of the Archipelia page, as the steps of the server wizard (PageSteps.h): 1 Options,
// 2 Connect, 3 Playing. Connection goes through ArchipeliaService, so the CVars (Options/ApCVars.h) stay the single
// source of the fields.

// 0 while the client is not connecting; 2 while it connects (the Connect step stays, with Disconnect); 3 once connected.
int ServerSessionStep();

// Connect step: Address, Password, Name rows and the client toggles (Death Link and the others).
void DrawServerJoinStep();
// Playing: server information, the bound save file and seed step, the players, the client toggles, the overlay window
// buttons and the Archipelago options read-only.
void DrawServerSessionStep();
// The line under the container: the whole connection status on the left, wrapped; on the right "Next: Connect"
// (Options step), "Connect" (Connect step) or the red "Disconnect". `step` is the step the page shows.
void DrawServerAction(int step);
// True while the client is connected to the room (the Hints / Console / Status overlay buttons are shown then).
bool ServerInRoom();

// The Hints, Console and Status overlay window toggles on one row (shared by the server and the lobby session).
void DrawWindowButtons();

// The seed step shared by the server and the lobby session: what to do next on File Select once the room's seed is built
// by itself (ApAutoSeed), and the Try again / Use the room's seed again buttons for a failed or replaced seed (nothing
// when the loaded file is already bound).
void DrawSeedBanner();

// Which save file this room is tied to (shared by the server and the lobby session).
void DrawBoundLine();

} // namespace Archipelia

#endif // __cplusplus
