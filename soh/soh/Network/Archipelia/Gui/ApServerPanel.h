#pragma once

#ifdef __cplusplus

namespace Archipelia {

// Archipelia: the page of the Archipelia tab in Archipelago server mode. Address, slot name, password, Connect and
// Disconnect, status, the "seed ready" banner, DeathLink and the buttons for the console and hint windows. Connection
// goes through ArchipeliaService, so the CVars (Options/ApCVars.h) stay the single source of the fields.
void DrawServerPanel();

// Lobby mode is not implemented yet: a placeholder text.
void DrawLobbyPlaceholder();

} // namespace Archipelia

#endif // __cplusplus
