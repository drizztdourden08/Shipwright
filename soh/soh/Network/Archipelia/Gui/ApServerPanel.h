#pragma once

#ifdef __cplusplus

namespace Archipelia {

// Archipelago server mode of the Archipelia page, in the three places the page draws it. Connection goes through
// ArchipeliaService, so the CVars (Options/ApCVars.h) stay the single source of the fields.
// Left panel: the Name row.
void DrawServerConfig();
// The big container: address, password, the bound save file, the seed step and the client toggles (DeathLink and the
// others).
void DrawServerPane();
// The line under the container: the connection status on the left, Connect / Disconnect on the right.
void DrawServerAction();
// True while the client is connected to the room (the Hints / Console / Status overlay buttons are shown then).
bool ServerInRoom();

// The Hints, Console and Status overlay window toggles on one row (shared by the server and the lobby session).
void DrawWindowButtons();

// The seed step shared by the server and the lobby session: the "Prepare seed" button before a seed exists, and the
// instructions for File Select once it does (nothing when the loaded file is already bound).
void DrawSeedBanner();

} // namespace Archipelia

#endif // __cplusplus
