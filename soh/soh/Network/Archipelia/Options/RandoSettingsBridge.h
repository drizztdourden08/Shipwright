#pragma once

#ifdef __cplusplus

#include <string>
#include <vector>

#include "soh/Network/Archipelia/Options/OptionSchema.h"
#include "soh/Network/Archipelia/Options/OptionValues.h"
#include "soh/Network/Archipelia/Options/RandoSettingsMap.h"

// The game side of the Randomizer tab bridge: the real CVars behind RandoSettingsMap.h. The Archipelia Options page
// has no copy of the game options; the player YAML takes them from the Randomizer tab (ReadFromRandomizer), and an
// imported YAML is written back into it (WriteToRandomizer).

namespace Archipelia {

// The apworld values the Randomizer tab's current settings (and its Tricks tab) stand for, and the settings the
// apworld cannot represent that are not at their default. Cheap enough to call every frame.
RandoReading ReadFromRandomizer(const OptionSchema& schema);

// Sets the Randomizer tab to the given apworld values: the CVars of the mapped settings and the enabled tricks, then
// refreshes the Randomizer menus and saves the config like the menu does. Returns what the tab cannot say exactly.
std::vector<std::string> WriteToRandomizer(const OptionValues& values, const OptionSchema& schema);

} // namespace Archipelia

#endif
