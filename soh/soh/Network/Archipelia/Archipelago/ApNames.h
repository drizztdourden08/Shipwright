#pragma once

// Archipelia: name and option mapping between the oot_soh apworld (slot_data, item and location names) and the
// 9.3.1 randomizer (RandomizerSettingKey, item names). Pure data plus small helpers, no game state.
//
// SanitizeName follows the text box character list of the community client (jeromkiller/Shipwright_archipellago
// (Harkipellago)).

#ifdef __cplusplus

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "soh/Enhancements/randomizer/randomizerTypes.h"

namespace Archipelia {
namespace ApNames {

// How a slot_data value turns into an OptionValue index.
enum class ApValueKind {
    Direct, // the value is the index (same order in the apworld and in 9.3.1, or a boolean)
    Offset, // index = value + offset (NumOpts options that start above 0)
    Table,  // index = table[value] (orders differ, or 9.3.1 has extra values)
};

struct ApOptionRule {
    const char* slotKey;
    RandomizerSettingKey key;
    ApValueKind kind;
    int offset;             // Offset
    const uint8_t* table;   // Table
    size_t tableSize;       // Table
};

// Every slot_data key that maps to exactly one 9.3.1 option. Keys that need code (trials, boss key, bridge totals,
// triforce hunt, Zelda skip, boss souls, starting age) are handled by ApSeedBuilder directly.
const std::vector<ApOptionRule>& OptionRules();

// Both directions of one rule. ToSohIndex is what the seed builder applies to a slot_data value; ToApValue is its
// inverse, used to write the Randomizer tab's settings into the player YAML (Options/RandoSettingsMap). ToSohIndex
// is empty for a value past the table; ToApValue is empty when no apworld value turns into that 9.3.1 index (a
// choice the apworld does not have). Direct and Offset rules answer for every number: the caller range checks.
std::optional<int> ToSohIndex(const ApOptionRule& rule, int apValue);
std::optional<int> ToApValue(const ApOptionRule& rule, int sohIndex);

// The options.json row of a rule. It is the slot_data key, except where the apworld names the row differently
// (the slot_data "no_logic" is the row "true_no_logic").
std::string SchemaKey(const ApOptionRule& rule);

// 9.3.1 settings with no apworld counterpart that are not forced off by the builder but still have no effect on an
// Archipelago seed (starting items, price ranges, item pool, hint distribution, ...). Listed so the Randomizer
// tab's coverage report can tell the player.
const std::vector<RandomizerSettingKey>& NotRepresentableOptions();

// slot_data keys that have no 9.3.1 equivalent. The builder logs them and ignores them.
const std::vector<std::string>& UnmappedSlotKeys();

// RSK_SHUFFLE_* options of 9.3.1 that the apworld does not know. The builder forces them off.
const std::vector<RandomizerSettingKey>& ForcedOffOptions();

// RSK_SHUFFLE_* options the builder deliberately sets (rules + special cases). Used to spot new shuffles.
bool IsKnownShuffleOption(RandomizerSettingKey key);

// Apworld item name -> SoH item name, when they differ. Returns the input when there is no entry.
std::string ItemNameCompat(const std::string& apName);
// Apworld location name -> SoH location name, when they differ. Returns the input when there is no entry.
std::string LocationNameCompat(const std::string& apName);

// Replaces characters the text boxes cannot draw by "[?]". UTF-8 aware.
std::string SanitizeName(const std::string& name);

// Possessive of a player name for hint texts: "Link's", "Chris'". Sanitized.
std::string PossessiveName(const std::string& player);

} // namespace ApNames
} // namespace Archipelia

#endif // __cplusplus
