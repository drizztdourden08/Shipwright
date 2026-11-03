#pragma once

#ifdef __cplusplus

namespace Archipelia {

// Archipelia: the page of the Archipelia tab in Archipelago server mode. Address, slot name, password, Connect and
// Disconnect, status, the "seed ready" banner, DeathLink and the buttons for the console and hint windows. Connection
// goes through ArchipeliaService, so the CVars (Options/ApCVars.h) stay the single source of the fields.
void DrawServerPanel();

// The seed step shared by the server and the lobby panel: the "Prepare seed" button before a seed exists, and the
// instructions for File Select once it does (nothing when the loaded file is already bound).
void DrawSeedBanner();

} // namespace Archipelia

#endif // __cplusplus
