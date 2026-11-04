#pragma once

#ifdef __cplusplus

namespace Archipelia {

// Draws the "Archipelago options" row at the bottom of the Archipelia page: a collapsing header (closed by default,
// remembered in a CVar) and, when open, three columns. Column 1: a note that the game options come from the Randomizer
// tab, the Open Randomizer tab button, the left-out line, the YAML tools (path, Import, Export, Copy, Paste, Reset) and
// a collapsed YAML preview. Columns 2 and 3: the Archipelago-only rows by concern (World, Logic, Item pool & traps,
// Prices, and Other for any key no group names). The player name is in the config panel at the top of the page.
// Meant to be called from a WIDGET_CUSTOM function every frame.
void DrawArchipelagoOptions();

// Whether the section is open, set it (not saved to disk until the next config save), and ask the page to scroll the
// section header to the top for the next few frames (the autotest "options" capture).
bool OptionsSectionOpen();
void SetOptionsSectionOpen(bool open);
void ScrollToOptionsSection();

} // namespace Archipelia

#endif
