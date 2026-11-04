// Archipelia: the Randomizer tab's settings <-> the apworld option rows (see RandoSettingsMap.h).
//
// Forward (apworld value -> Randomizer setting) is what ApSeedBuilderOptions.cpp applies to slot_data; the code-mapped
// options below mirror its ApplyStartingAgeAndZelda, ApplyBossKeyAndSoul, ApplyWinCondition, ApplyFishAndKeyRings and
// ApplyTrials, and each has its inverse in the matching Read function.

#include "soh/Network/Archipelia/Options/RandoSettingsMap.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <set>

#include "soh/Network/Archipelia/Archipelago/ApNames.h"

namespace Archipelia {

namespace {

// Rows ApSeedBuilder sets with code and that the Randomizer tab feeds, besides the one-to-one rules of ApNames.
const char* const kCodeMappedRows[] = {
    "starting_age",
    "skip_child_zelda",
    "ganons_trials",
    "ganons_trials_count",
    "triforce_hunt",
    "triforce_hunt_pieces_total",
    "triforce_hunt_pieces_required_percentage",
    "ganons_castle_boss_key",
    "ganons_castle_boss_key_stones_required",
    "ganons_castle_boss_key_medallions_required",
    "ganons_castle_boss_key_dungeon_rewards_required",
    "ganons_castle_boss_key_dungeons_required",
    "ganons_castle_boss_key_skull_tokens_required",
    "ganons_castle_boss_key_greg_modifier",
    "tricks_in_logic",
};

// ganons_castle_boss_key modes 3..7 (the LACS triggers), like ApplyBossKeyAndSoul.
struct BossKeyTrigger {
    int option;
    RandomizerSettingKey countKey;
    const char* countRow;
};
const BossKeyTrigger kBossKeyTriggers[] = {
    { RO_GANON_BOSS_KEY_STONES, RSK_GBK_STONE_COUNT, "ganons_castle_boss_key_stones_required" },
    { RO_GANON_BOSS_KEY_MEDALLIONS, RSK_GBK_MEDALLION_COUNT, "ganons_castle_boss_key_medallions_required" },
    { RO_GANON_BOSS_KEY_REWARDS, RSK_GBK_REWARD_COUNT, "ganons_castle_boss_key_dungeon_rewards_required" },
    { RO_GANON_BOSS_KEY_DUNGEONS, RSK_GBK_DUNGEON_COUNT, "ganons_castle_boss_key_dungeons_required" },
    { RO_GANON_BOSS_KEY_TOKENS, RSK_GBK_TOKEN_COUNT, "ganons_castle_boss_key_skull_tokens_required" },
};
const int kFirstTriggerMode = 3;

// The apworld value of a row in the form OptionValues keeps. 'clamp' pulls a range into its bounds.
std::optional<Json> StoredFromAp(const OptionDef& def, int apValue, bool clamp) {
    switch (def.kind) {
        case OptionKind::Toggle:
            return Json(apValue != 0);
        case OptionKind::Choice:
            for (const OptionChoice& choice : def.choices) {
                if (choice.id == apValue) {
                    return Json(choice.value);
                }
            }
            return std::nullopt;
        case OptionKind::Range: {
            double value = apValue;
            if (value < def.rangeMin || value > def.rangeMax) {
                if (!clamp) {
                    return std::nullopt;
                }
                value = std::clamp(value, def.rangeMin, def.rangeMax);
            }
            return Json(static_cast<int64_t>(value));
        }
        default:
            return std::nullopt;
    }
}

// The inverse of StoredFromAp: the number the apworld knows the stored value by.
std::optional<int> ApFromStored(const OptionDef& def, const Json& stored) {
    switch (def.kind) {
        case OptionKind::Toggle:
            return stored.is_boolean() ? std::optional<int>(stored.get<bool>() ? 1 : 0) : std::nullopt;
        case OptionKind::Choice:
            for (const OptionChoice& choice : def.choices) {
                if (stored.is_string() && choice.value == stored.get<std::string>()) {
                    return static_cast<int>(choice.id);
                }
            }
            return std::nullopt;
        case OptionKind::Range: {
            int64_t number = 0;
            if (stored.is_number() && JsonIntegral(stored, number)) {
                return static_cast<int>(number);
            }
            return std::nullopt;
        }
        default:
            return std::nullopt;
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Randomizer tab -> apworld values

class Reader {
  public:
    Reader(const RandoSettingSource& source, const OptionSchema& schema) : source_(source), schema_(schema) {
    }

    std::optional<int> Value(RandomizerSettingKey key) const {
        return source_.Value(key);
    }

    // Sets a row from an apworld number. False when the schema has no such row or the row has no such value.
    bool Put(const std::string& row, int apValue, bool clamp = false) {
        const OptionDef* def = schema_.Find(row);
        const std::optional<Json> stored = def == nullptr ? std::nullopt : StoredFromAp(*def, apValue, clamp);
        if (!stored.has_value()) {
            return false;
        }
        PutJson(row, *stored);
        return true;
    }

    void PutJson(const std::string& row, const Json& stored) {
        for (auto& entry : reading_.values) {
            if (entry.first == row) {
                entry.second = stored;
                return;
            }
        }
        reading_.values.emplace_back(row, stored);
    }

    // The setting is not at its default and the apworld cannot take it: name it once.
    void Ignore(RandomizerSettingKey key) {
        if (source_.IsDefault(key)) {
            return;
        }
        std::string name = source_.Name(key);
        if (name.empty()) {
            name = source_.EnumName(key);
        }
        if (std::find(reading_.ignored.begin(), reading_.ignored.end(), name) == reading_.ignored.end()) {
            reading_.ignored.push_back(name);
        }
    }

    const RandoSettingSource& Source() const {
        return source_;
    }
    const OptionSchema& Schema() const {
        return schema_;
    }
    RandoReading Take() {
        return std::move(reading_);
    }

  private:
    const RandoSettingSource& source_;
    const OptionSchema& schema_;
    RandoReading reading_;
};

void ReadRules(Reader& reader) {
    for (const ApNames::ApOptionRule& rule : ApNames::OptionRules()) {
        const std::optional<int> index = reader.Value(rule.key);
        if (!index.has_value()) {
            continue;
        }
        int sohIndex = *index;
        // The builder sets the egg to "skip Talon" itself when skip_child_zelda is on; for the shuffle it is vanilla.
        if (rule.key == RSK_SHUFFLE_WEIRD_EGG && sohIndex == RO_WEIRD_EGG_SKIP_TALON) {
            sohIndex = RO_WEIRD_EGG_VANILLA;
        }
        const std::optional<int> apValue = ApNames::ToApValue(rule, sohIndex);
        if (!apValue.has_value() || !reader.Put(ApNames::SchemaKey(rule), *apValue, true)) {
            if (reader.Schema().Find(ApNames::SchemaKey(rule)) != nullptr) {
                reader.Ignore(rule.key);
            }
        }
    }
}

// Inverse of the shuffle_boss_souls table (which maps "on" and "on plus Ganon's" to the same setting) and of the
// Ganon's soul rule of ApplyBossKeyAndSoul.
void ReadBossSouls(Reader& reader) {
    const std::optional<int> souls = reader.Value(RSK_SHUFFLE_BOSS_SOULS);
    const std::optional<int> ganon = reader.Value(RSK_GANONS_SOUL);
    if (!souls.has_value() || *souls != RO_BOSS_SOULS_ON || !ganon.has_value()) {
        return;
    }
    if (*ganon != RO_GANONS_SOUL_STARTWITH) {
        reader.Put("shuffle_boss_souls", 2);
    }
    if (*ganon >= RO_GANONS_SOUL_STONES) {
        reader.Ignore(RSK_GANONS_SOUL); // a trigger for the soul: the apworld only shuffles it
    }
}

void ReadStartingAgeAndZelda(Reader& reader) {
    if (const auto age = reader.Value(RSK_STARTING_AGE)) {
        if (*age == RO_AGE_CHILD || *age == RO_AGE_ADULT) {
            reader.Put("starting_age", *age == RO_AGE_ADULT ? 1 : 0);
        } else {
            reader.Ignore(RSK_STARTING_AGE);
        }
    }
    if (const auto letter = reader.Value(RSK_STARTING_ZELDAS_LETTER)) {
        reader.Put("skip_child_zelda", *letter != 0 ? 1 : 0);
    }
}

void ReadTrials(Reader& reader) {
    if (const auto trials = reader.Value(RSK_GANONS_TRIALS)) {
        if (*trials == RO_GANONS_TRIALS_SKIP || *trials == RO_GANONS_TRIALS_SET_NUMBER) {
            reader.Put("ganons_trials", *trials == RO_GANONS_TRIALS_SET_NUMBER ? 1 : 0);
        } else {
            reader.Ignore(RSK_GANONS_TRIALS);
        }
    }
    if (const auto count = reader.Value(RSK_TRIAL_COUNT)) {
        reader.Put("ganons_trials_count", *count, true);
    }
}

void ReadWinCondition(Reader& reader) {
    const std::optional<int> wincon = reader.Value(RSK_WINCON);
    if (!wincon.has_value()) {
        return;
    }
    if (*wincon == RO_WINCON_DEFEAT_GANON) {
        reader.Put("triforce_hunt", 0);
    } else if (*wincon == RO_WINCON_TRIFORCE_PIECES) {
        reader.Put("triforce_hunt", 1);
        const int total = std::clamp(reader.Value(RSK_TRIFORCE_HUNT_PIECES_TOTAL).value_or(30), 1, 100);
        reader.Put("triforce_hunt_pieces_total", total, true);
        if (const auto required = reader.Value(RSK_WINCON_TRIFORCE_COUNT)) {
            reader.Put("triforce_hunt_pieces_required_percentage",
                       static_cast<int>(std::lround(100.0 * *required / total)), true);
        }
    } else {
        reader.Ignore(RSK_WINCON); // another win condition (stones, medallions, ...) is not in the apworld
    }
}

void ReadBossKey(Reader& reader) {
    const std::optional<int> mode = reader.Value(RSK_GANONS_BOSS_KEY);
    if (!mode.has_value()) {
        return;
    }
    if (*mode == RO_GANON_BOSS_KEY_VANILLA) {
        reader.Put("ganons_castle_boss_key", 0);
        return;
    }
    if (*mode == RO_GANON_BOSS_KEY_ANYWHERE) {
        reader.Put("ganons_castle_boss_key", 1);
        return;
    }
    for (size_t i = 0; i < std::size(kBossKeyTriggers); i++) {
        const BossKeyTrigger& trigger = kBossKeyTriggers[i];
        if (*mode != trigger.option) {
            continue;
        }
        reader.Put("ganons_castle_boss_key", kFirstTriggerMode + static_cast<int>(i));
        if (const auto count = reader.Value(trigger.countKey)) {
            reader.Put(trigger.countRow, *count, true);
        }
        if (const auto greg = reader.Value(RSK_GBK_OPTIONS)) {
            reader.Put("ganons_castle_boss_key_greg_modifier", *greg);
        }
        return;
    }
    reader.Ignore(RSK_GANONS_BOSS_KEY); // own dungeon, any dungeon, overworld, start with, triforce pieces
}

void ReadTricks(Reader& reader) {
    const OptionDef* def = reader.Schema().Find("tricks_in_logic");
    if (def == nullptr) {
        return;
    }
    const std::vector<std::string> enabled = reader.Source().EnabledTricks();
    Json names = Json::array();
    for (const std::string& name : def->names) { // schema order, so the YAML does not depend on the click order
        if (std::find(enabled.begin(), enabled.end(), name) != enabled.end()) {
            names.push_back(name);
        }
    }
    reader.PutJson("tricks_in_logic", names);
}

void ReadIgnored(Reader& reader) {
    for (const RandomizerSettingKey key : ApNames::ForcedOffOptions()) {
        reader.Ignore(key);
    }
    for (const RandomizerSettingKey key : ApNames::NotRepresentableOptions()) {
        reader.Ignore(key);
    }
    for (int key = RSK_MQ_DUNGEON_RANDOM; key <= RSK_MQ_GANONS_CASTLE; key++) {
        reader.Ignore(static_cast<RandomizerSettingKey>(key));
    }
    // A shuffle of a later SoH version that the apworld cannot know (the builder forces it off).
    for (int key = 0; key < RSK_MAX; key++) {
        const auto setting = static_cast<RandomizerSettingKey>(key);
        if (!ApNames::IsKnownShuffleOption(setting) && !reader.Source().IsDefault(setting) &&
            reader.Source().EnumName(setting).starts_with("RSK_SHUFFLE_")) {
            reader.Ignore(setting);
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------
// apworld values -> Randomizer tab

class Planner {
  public:
    Planner(const OptionValues& values, const OptionSchema& schema) : values_(values), schema_(schema) {
    }

    std::optional<int> Ap(const std::string& row) const {
        const OptionDef* def = schema_.Find(row);
        const Json* stored = values_.Get(row);
        return def == nullptr || stored == nullptr ? std::nullopt : ApFromStored(*def, *stored);
    }

    void Write(RandomizerSettingKey key, int index) {
        if (index >= 0 && index <= 255) {
            plan_.writes.push_back({ key, index });
        }
    }

    void Note(const std::string& note) {
        plan_.notes.push_back(note);
    }

    RandoWritePlan& Plan() {
        return plan_;
    }
    const OptionValues& Values() const {
        return values_;
    }
    const OptionSchema& Schema() const {
        return schema_;
    }

  private:
    const OptionValues& values_;
    const OptionSchema& schema_;
    RandoWritePlan plan_;
};

void PlanRules(Planner& planner) {
    for (const ApNames::ApOptionRule& rule : ApNames::OptionRules()) {
        const std::optional<int> apValue = planner.Ap(ApNames::SchemaKey(rule));
        const std::optional<int> index = apValue.has_value() ? ApNames::ToSohIndex(rule, *apValue) : std::nullopt;
        if (index.has_value()) {
            planner.Write(rule.key, *index);
        }
    }
}

void PlanBossSoulsAndFish(Planner& planner) {
    // on_plus_ganons shuffles Ganon's soul, plain "on" starts with it (ApplyBossKeyAndSoul).
    if (const auto souls = planner.Ap("shuffle_boss_souls"); souls.has_value() && *souls >= 1) {
        planner.Write(RSK_GANONS_SOUL, *souls == 2 ? RO_GANONS_SOUL_ANYWHERE : RO_GANONS_SOUL_STARTWITH);
    }
    // A pond shuffle takes every pond fish (ApplyFishAndKeyRings).
    if (const auto fish = planner.Ap("shuffle_fish"); fish.has_value() && (*fish == 1 || *fish == 3)) {
        planner.Write(RSK_FISHSANITY_POND_COUNT, 15);
        planner.Write(RSK_FISHSANITY_AGE_SPLIT, 1);
    }
}

void PlanStartingAgeAndZelda(Planner& planner) {
    if (const auto age = planner.Ap("starting_age")) {
        planner.Write(RSK_STARTING_AGE, *age == 1 ? RO_AGE_ADULT : RO_AGE_CHILD);
        planner.Write(RSK_SELECTED_STARTING_AGE, *age == 1 ? RO_AGE_ADULT : RO_AGE_CHILD);
    }
    if (const auto skip = planner.Ap("skip_child_zelda")) {
        planner.Write(RSK_STARTING_ZELDAS_LETTER, *skip != 0 ? 1 : 0);
    }
}

void PlanTrials(Planner& planner) {
    if (const auto trials = planner.Ap("ganons_trials")) {
        planner.Write(RSK_GANONS_TRIALS, *trials == 0 ? RO_GANONS_TRIALS_SKIP : RO_GANONS_TRIALS_SET_NUMBER);
    }
    if (const auto count = planner.Ap("ganons_trials_count")) {
        planner.Write(RSK_TRIAL_COUNT, *count);
    }
}

void PlanWinCondition(Planner& planner) {
    const std::optional<int> hunt = planner.Ap("triforce_hunt");
    if (!hunt.has_value()) {
        return;
    }
    if (*hunt == 0) {
        planner.Write(RSK_WINCON, RO_WINCON_DEFEAT_GANON);
        return;
    }
    planner.Write(RSK_WINCON, RO_WINCON_TRIFORCE_PIECES);
    const int total = planner.Ap("triforce_hunt_pieces_total").value_or(30);
    planner.Write(RSK_TRIFORCE_HUNT_PIECES_TOTAL, total); // before the required count, whose range follows it
    planner.Write(RSK_TRIFORCE_HUNT_PIECES_LOCATION, RO_TRIFORCE_HUNT_LOCATION_ANYWHERE);
    const int percent = planner.Ap("triforce_hunt_pieces_required_percentage").value_or(60);
    planner.Write(RSK_WINCON_TRIFORCE_COUNT, std::clamp(static_cast<int>(std::lround(total * percent / 100.0)), 1, total));
}

void PlanBossKey(Planner& planner) {
    const std::optional<int> mode = planner.Ap("ganons_castle_boss_key");
    if (!mode.has_value()) {
        return;
    }
    if (*mode == 0) {
        planner.Write(RSK_GANONS_BOSS_KEY, RO_GANON_BOSS_KEY_VANILLA);
    } else if (*mode == 1 || *mode == 2) {
        planner.Write(RSK_GANONS_BOSS_KEY, RO_GANON_BOSS_KEY_ANYWHERE);
        if (*mode == 2) {
            planner.Note("Ganon's Castle Boss Key: \"LACS vanilla\" has no Randomizer setting, set to Anywhere.");
        }
    } else if (*mode >= kFirstTriggerMode && *mode < kFirstTriggerMode + static_cast<int>(std::size(kBossKeyTriggers))) {
        const BossKeyTrigger& trigger = kBossKeyTriggers[*mode - kFirstTriggerMode];
        planner.Write(RSK_GANONS_BOSS_KEY, trigger.option);
        planner.Write(trigger.countKey, planner.Ap(trigger.countRow).value_or(0));
        planner.Write(RSK_GBK_OPTIONS, planner.Ap("ganons_castle_boss_key_greg_modifier").value_or(0));
    }
}

void PlanTricks(Planner& planner) {
    const Json* tricks = planner.Values().Get("tricks_in_logic");
    if (tricks == nullptr || !tricks->is_array()) {
        return;
    }
    planner.Plan().setsTricks = true;
    for (const Json& name : *tricks) {
        if (name.is_string()) {
            planner.Plan().enabledTricks.push_back(name.get<std::string>());
        }
    }
}

} // namespace

RandoReading ReadRandoSettings(const RandoSettingSource& source, const OptionSchema& schema) {
    Reader reader(source, schema);
    ReadRules(reader);
    ReadBossSouls(reader);
    ReadStartingAgeAndZelda(reader);
    ReadTrials(reader);
    ReadWinCondition(reader);
    ReadBossKey(reader);
    ReadTricks(reader);
    ReadIgnored(reader);
    return reader.Take();
}

size_t ApplyReading(const RandoReading& reading, OptionValues& values) {
    size_t changed = 0;
    for (const auto& [row, value] : reading.values) {
        const Json* before = values.Get(row);
        const bool same = before != nullptr && *before == value;
        if (values.Set(row, value) && !same) {
            changed++;
        }
    }
    return changed;
}

RandoWritePlan PlanRandoWrites(const OptionValues& values, const OptionSchema& schema) {
    Planner planner(values, schema);
    PlanRules(planner);
    PlanBossSoulsAndFish(planner);
    PlanStartingAgeAndZelda(planner);
    PlanTrials(planner);
    PlanWinCondition(planner);
    PlanBossKey(planner);
    PlanTricks(planner);
    return std::move(planner.Plan());
}

bool IsRandoFedKey(const std::string& schemaKey) {
    static const std::set<std::string> fed = [] {
        std::set<std::string> keys(std::begin(kCodeMappedRows), std::end(kCodeMappedRows));
        for (const ApNames::ApOptionRule& rule : ApNames::OptionRules()) {
            keys.insert(ApNames::SchemaKey(rule));
        }
        return keys;
    }();
    return fed.contains(schemaKey);
}

std::vector<std::string> ArchipelagoOnlyKeys(const OptionSchema& schema) {
    std::vector<std::string> keys;
    for (const OptionDef& def : schema.Options()) {
        if (!IsRandoFedKey(def.key)) {
            keys.push_back(def.key);
        }
    }
    return keys;
}

} // namespace Archipelia
