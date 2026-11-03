#pragma once

// Archipelia: hints of an Archipelago seed. Hints that point into another world cannot use the game's own hint
// objects (they name areas of this world), so they are built as HINT_TYPE_MESSAGE hints with the text final. The rando
// save keeps those as plain strings.

#ifdef __cplusplus

#include <string>

#include "ApInterfaces.h"

namespace Archipelia {
namespace ApHints {

// slot_data static_hints (the ones that point to another world or to a location of this world) and gossip stones as
// MESSAGE hints, then CreateStaticHints() for everything the game can say by itself (altars without the option, the
// Ganondorf joke, Skulltula people, scrubs...). Needs the options and the placed items already set.
void BuildHints(const ApSnapshot& snapshot);

// Text pieces, following the hint clarity option. Exposed for the fixture command and for tests.
// "<item or group> for <player>" (no suffix for own items).
std::string ItemText(const ApSnapshot& snapshot, const ApScout& scout);
// "<player>'s <location, group or world>".
std::string LocationText(const ApSnapshot& snapshot, const ApStaticHintTarget& target);

} // namespace ApHints
} // namespace Archipelia

#endif // __cplusplus
