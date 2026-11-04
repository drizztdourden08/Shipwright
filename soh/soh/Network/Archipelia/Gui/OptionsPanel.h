#pragma once

#ifdef __cplusplus

namespace Archipelia {

// Draws the "Archipelago options" column of the Archipelia page: a button to the Randomizer tab (the game options live
// there and the YAML takes them from it), the Archipelago-only rows, the YAML import and export, and a collapsed YAML
// preview. The player name is in the Connect column. Meant to be called from a WIDGET_CUSTOM function every frame.
void DrawArchipelagoOptions();

} // namespace Archipelia

#endif
