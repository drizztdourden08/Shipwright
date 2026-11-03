#pragma once

// Archipelia: the three foreign item RandomizerGets (RG_ARCHIPELAGO_ITEM_*) that stand in for items of other worlds.
// Added to the item table at ShipInit (RegisterForeignItems) so item_list.cpp stays untouched.

#ifdef __cplusplus

#include "soh/Enhancements/randomizer/randomizerTypes.h"

namespace Archipelia {
namespace ApItems {

// Class of a foreign item: AP_FLAG_PROGRESSION or AP_FLAG_TRAP -> progression, AP_FLAG_USEFUL -> useful, else junk.
RandomizerGet ForeignItemFor(unsigned apFlags);
bool IsForeignItem(RandomizerGet rg);

// Writes the three table entries. Safe to call again.
void RegisterForeignItems();
// True when the entries are in the item table and the lookup by name finds them. Logs and asserts otherwise.
bool VerifyForeignItems();

} // namespace ApItems
} // namespace Archipelia

#endif // __cplusplus
