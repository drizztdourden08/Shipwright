#pragma once

#ifdef __cplusplus

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "soh/Enhancements/randomizer/randomizerEnums.h"
#include "soh/Network/Archipelia/Options/OptionSchema.h"
#include "soh/Network/Archipelia/Options/OptionValues.h"

// The map between the Randomizer tab's settings and the rows of the apworld option schema, in both directions, with
// no game state in it (Options/RandoSettingsBridge.cpp reads and writes the real CVars and calls this).
//
// The one-to-one rules are the table in Archipelago/ApNames.cpp: ApNames::ToSohIndex is what the seed builder
// applies to slot_data, ApNames::ToApValue its inverse used here. The options the builder sets with code (starting
// age, Zelda skip, trials, triforce hunt, Ganon's boss key and soul, tricks) have their inverse and forward in
// RandoSettingsMap.cpp, next to each other. When ApSeedBuilderOptions.cpp changes one of them, change that pair.

namespace Archipelia {

// Where the settings come from: the Randomizer tab's CVars in the game, a fixture in the golden test.
class RandoSettingSource {
  public:
    virtual ~RandoSettingSource() = default;
    // The option index of a setting as the Randomizer tab holds it; empty when the source does not know it (the
    // option is then left as it is).
    virtual std::optional<int> Value(RandomizerSettingKey key) const = 0;
    // True while the setting still has the value the Randomizer tab starts with.
    virtual bool IsDefault(RandomizerSettingKey key) const = 0;
    // The name the Randomizer tab shows for the setting.
    virtual std::string Name(RandomizerSettingKey key) const = 0;
    // "RSK_SHUFFLE_..." (to spot shuffles of a later SoH version the apworld cannot know).
    virtual std::string EnumName(RandomizerSettingKey key) const = 0;
    // The names (the apworld spells them like the Tricks tab) of the tricks that are switched on.
    virtual std::vector<std::string> EnabledTricks() const = 0;
};

struct RandoReading {
    // Schema key -> value in the form OptionValues keeps (see OptionCheck.h), for every row the Randomizer tab feeds.
    std::vector<std::pair<std::string, Json>> values;
    // Names of settings that are not at their default and that the apworld cannot represent (forced off, MQ
    // dungeons, entrance shuffles, a shuffle this build does not know, a value the apworld has no choice for).
    std::vector<std::string> ignored;

    bool operator==(const RandoReading& other) const {
        return values == other.values && ignored == other.ignored;
    }
};

// The apworld option values the current Randomizer settings stand for. Settings the apworld cannot represent leave
// the row out of 'values' (the caller's value, normally the apworld default, stays) and are named in 'ignored'.
RandoReading ReadRandoSettings(const RandoSettingSource& source, const OptionSchema& schema);

// Sets every value of the reading on 'values'; returns how many rows changed value.
size_t ApplyReading(const RandoReading& reading, OptionValues& values);

struct RandoWrite {
    RandomizerSettingKey key;
    int index;
};

struct RandoWritePlan {
    std::vector<RandoWrite> writes;          // in the order they must be set (a total before its required count)
    std::vector<std::string> enabledTricks;  // tricks_in_logic, the Tricks tab is set to exactly these
    bool setsTricks = false;
    std::vector<std::string> notes;          // what the Randomizer tab cannot say exactly, one line each
};

// What the Randomizer tab must be set to for the given apworld values (an imported YAML). Rows that are not fed by the
// Randomizer tab (ArchipelagoOnlyKeys) are not in the plan.
RandoWritePlan PlanRandoWrites(const OptionValues& values, const OptionSchema& schema);

// True when a Randomizer setting (or the Tricks tab) feeds the row.
bool IsRandoFedKey(const std::string& schemaKey);
// The rows nothing in the Randomizer tab feeds, in schema order: they keep their value in OptionValues and stay
// editable on the Archipelia Options page.
std::vector<std::string> ArchipelagoOnlyKeys(const OptionSchema& schema);

} // namespace Archipelia

#endif
