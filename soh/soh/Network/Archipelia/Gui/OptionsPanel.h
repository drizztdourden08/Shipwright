#pragma once

#ifdef __cplusplus

namespace Archipelia {

// The Options step of the Archipelia page (the content of the container). Row 1: the note that every game option comes
// from the Randomizer tab, the Open Randomizer tab button, the left-out line, the YAML tools (path, Import, Export,
// Copy, Paste, Reset) and a collapsed YAML preview. Row 2: a line on what the options are for, then two columns with
// the Archipelago-only rows by concern (World, Logic, Item pool & traps | Prices, Other; Other catches any key no group
// names). Locked while a lobby or a room is going. The player name is on the Join lobby / Connect step.
// Meant to be called from a WIDGET_CUSTOM function every frame.
void DrawOptionsStep();

// The same option groups, read-only (greyed out): shown at the bottom of the Playing step.
void DrawOptionsReadOnly();

} // namespace Archipelia

#endif
