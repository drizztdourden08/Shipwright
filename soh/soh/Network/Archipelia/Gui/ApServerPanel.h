#pragma once

#ifdef __cplusplus

namespace Archipelia {

// Archipelago server mode of the Archipelia page, in the two columns it is drawn in. Connection goes through
// ArchipeliaService, so the CVars (Options/ApCVars.h) stay the single source of the fields.
// Column "Connect": address, name, password, Connect and Disconnect.
void DrawServerConnect();
// Column "Session": connection status, the bound save file, the seed step, the Hints / Console / Status overlay
// buttons, DeathLink and the other client toggles.
void DrawServerSession();

// The Hints, Console and Status overlay window toggles on one row (shared by the server and the lobby session).
void DrawWindowButtons();

// The seed step shared by the server and the lobby session: the "Prepare seed" button before a seed exists, and the
// instructions for File Select once it does (nothing when the loaded file is already bound).
void DrawSeedBanner();

} // namespace Archipelia

#endif // __cplusplus
