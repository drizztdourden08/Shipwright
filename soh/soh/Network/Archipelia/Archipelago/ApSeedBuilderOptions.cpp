// Archipelia: slot_data to Rando::Context options.
//
// Derived from ParseArchipelagoOptions of the community client jeromkiller/Shipwright_archipellago (Harkipellago),
// reworked for 9.3.1: value orders differ in places (see ApNames.cpp tables), the boss key and win condition options
// were decoupled, and there are new shuffles the apworld does not know.
//
// Context::FinalizeSettings is deliberately not called: it re-rolls trials and key rings and may change the starting
// age. The derived state (GBK condition, win condition, trials, key rings) is set here from slot_data instead.

#include "ApSeedBuilder.h"

#include <optional>
#include <string_view>

#include <spdlog/spdlog.h>

#include "ApNames.h"
#include "soh/Enhancements/randomizer/SeedContext.h"
#include "soh/Enhancements/randomizer/dungeon.h"
#include "soh/Enhancements/randomizer/randomizerEnumStrings.h"
#include "soh/Enhancements/randomizer/settings.h"
#include "soh/Enhancements/randomizer/static_data.h"
#include "soh/Enhancements/randomizer/trial.h"

namespace Archipelia {
namespace ApSeedBuilder {
namespace Detail {

namespace {

using nlohmann::json;

// slot_data numbers come as ints or booleans (Toggle options).
std::optional<int> ReadInt(const json& value) {
    if (value.is_boolean()) {
        return value.get<bool>() ? 1 : 0;
    }
    if (value.is_number()) {
        return value.get<int>();
    }
    return std::nullopt;
}

std::optional<int> SlotInt(const json& slotData, const char* key) {
    const auto it = slotData.find(key);
    if (it == slotData.end()) {
        return std::nullopt;
    }
    return ReadInt(*it);
}

void SetOption(RandomizerSettingKey key, int index) {
    if (index < 0 || index > 255) {
        SPDLOG_ERROR("[Archipelia] option {} index {} is out of range", key, index);
        return;
    }
    Rando::Context::GetInstance()->GetOption(key).Set(static_cast<uint8_t>(index));
}

// Every setting back to its menu default, so options added by a later 9.3.x do not keep a value of an earlier seed.
void ResetOptionsToDefault() {
    const auto ctx = Rando::Context::GetInstance();
    const auto& options = Rando::Settings::GetInstance()->GetAllOptions();
    for (size_t i = 0; i < options.size(); i++) {
        const Rando::Option& option = options[i];
        if (option.GetKey() != static_cast<RandomizerSettingKey>(i) ||
            option.GetCategory() != Rando::OptionCategory::Setting) {
            continue;
        }
        ctx->GetOption(option.GetKey()).Set(option.GetMenuOptionDefault());
    }
}

void ForceOffUnknownOptions() {
    for (const RandomizerSettingKey key : ApNames::ForcedOffOptions()) {
        SetOption(key, 0);
    }
    // Static shuffles already forced, no MQ dungeons, no entrance shuffle, fixed trials are set by the callers.
    for (int key = RSK_MQ_DUNGEON_RANDOM; key <= RSK_MQ_GANONS_CASTLE; key++) {
        SetOption(static_cast<RandomizerSettingKey>(key), 0);
    }
    // A shuffle added by a later 9.3.x that the apworld cannot know: refuse it, say so.
    for (int key = 0; key < RSK_MAX; key++) {
        const auto name = EnumToString(static_cast<RandomizerSettingKey>(key));
        if (name.starts_with("RSK_SHUFFLE_") && !ApNames::IsKnownShuffleOption(static_cast<RandomizerSettingKey>(key))) {
            SPDLOG_ERROR("[Archipelia] option {} is unknown to the apworld, forced off (add it to ApNames)", name);
            SetOption(static_cast<RandomizerSettingKey>(key), 0);
        }
    }
}

void ApplyRules(const json& slotData) {
    for (const ApNames::ApOptionRule& rule : ApNames::OptionRules()) {
        const auto value = SlotInt(slotData, rule.slotKey);
        if (!value.has_value()) {
            if (!slotData.contains(rule.slotKey)) {
                SPDLOG_DEBUG("[Archipelia] slot_data has no {}, option keeps its default", rule.slotKey);
            } else {
                SPDLOG_ERROR("[Archipelia] slot_data {} is not a number", rule.slotKey);
            }
            continue;
        }
        switch (rule.kind) {
            case ApNames::ApValueKind::Direct:
                SetOption(rule.key, *value);
                break;
            case ApNames::ApValueKind::Offset:
                SetOption(rule.key, *value + rule.offset);
                break;
            case ApNames::ApValueKind::Table:
                if (*value < 0 || static_cast<size_t>(*value) >= rule.tableSize) {
                    SPDLOG_ERROR("[Archipelia] slot_data {} has unknown value {}", rule.slotKey, *value);
                } else {
                    SetOption(rule.key, rule.table[*value]);
                }
                break;
        }
    }
}

void ApplyStartingAgeAndZelda(const json& slotData) {
    const int age = SlotInt(slotData, "starting_age").value_or(0);
    SetOption(RSK_STARTING_AGE, age == 1 ? RO_AGE_ADULT : RO_AGE_CHILD);
    SetOption(RSK_SELECTED_STARTING_AGE, age == 1 ? RO_AGE_ADULT : RO_AGE_CHILD);

    // Skip Child Zelda: start with Zelda's Letter (this makes 9.3.1 hand out Impa's song and skip the cutscene) and
    // with the egg already hatched. The apworld also sends both items as starting items.
    if (SlotInt(slotData, "skip_child_zelda").value_or(0) != 0) {
        SetOption(RSK_STARTING_ZELDAS_LETTER, 1);
        SetOption(RSK_SHUFFLE_WEIRD_EGG, RO_WEIRD_EGG_SKIP_TALON);
    }
}

void ApplyBossKeyAndSoul(const json& slotData) {
    const auto ctx = Rando::Context::GetInstance();
    const int mode = SlotInt(slotData, "ganons_castle_boss_key").value_or(0);
    struct Trigger {
        RandoOptionCheckTrigger condition;
        RandomizerSettingKey countKey;
        const char* slotKey;
        int option;
    };
    // lacs_stones..lacs_skull_tokens -> trigger modes (GBK check at the root, counted like the rainbow bridge)
    static const Trigger triggers[] = {
        { RO_CHECK_TRIGGER_STONES, RSK_GBK_STONE_COUNT, "ganons_castle_boss_key_stones_required",
          RO_GANON_BOSS_KEY_STONES },
        { RO_CHECK_TRIGGER_MEDALLIONS, RSK_GBK_MEDALLION_COUNT, "ganons_castle_boss_key_medallions_required",
          RO_GANON_BOSS_KEY_MEDALLIONS },
        { RO_CHECK_TRIGGER_REWARDS, RSK_GBK_REWARD_COUNT, "ganons_castle_boss_key_dungeon_rewards_required",
          RO_GANON_BOSS_KEY_REWARDS },
        { RO_CHECK_TRIGGER_DUNGEONS, RSK_GBK_DUNGEON_COUNT, "ganons_castle_boss_key_dungeons_required",
          RO_GANON_BOSS_KEY_DUNGEONS },
        { RO_CHECK_TRIGGER_TOKENS, RSK_GBK_TOKEN_COUNT, "ganons_castle_boss_key_skull_tokens_required",
          RO_GANON_BOSS_KEY_TOKENS },
    };
    ctx->GBKCondition(RO_CHECK_TRIGGER_NONE);
    if (mode == 0) {
        SetOption(RSK_GANONS_BOSS_KEY, RO_GANON_BOSS_KEY_VANILLA);
    } else if (mode == 1 || mode == 2) {
        // lacs_vanilla keeps the key at the Light Arrow cutscene location, which the scouts already place.
        SetOption(RSK_GANONS_BOSS_KEY, RO_GANON_BOSS_KEY_ANYWHERE);
    } else if (mode >= 3 && mode <= 7) {
        const Trigger& trigger = triggers[mode - 3];
        SetOption(RSK_GANONS_BOSS_KEY, trigger.option);
        SetOption(trigger.countKey, SlotInt(slotData, trigger.slotKey).value_or(0));
        SetOption(RSK_GBK_OPTIONS, SlotInt(slotData, "ganons_castle_boss_key_greg_modifier").value_or(0));
        ctx->GBKCondition(trigger.condition);
    } else {
        SPDLOG_ERROR("[Archipelia] slot_data ganons_castle_boss_key has unknown value {}", mode);
    }

    // shuffle_boss_souls = on_plus_ganons puts Ganon's soul in the item pool. Otherwise the player starts with it.
    ctx->GanonsSoulCondition(RO_CHECK_TRIGGER_NONE);
    const bool ganonsSoul = SlotInt(slotData, "shuffle_boss_souls").value_or(0) == 2;
    SetOption(RSK_GANONS_SOUL, ganonsSoul ? RO_GANONS_SOUL_ANYWHERE : RO_GANONS_SOUL_STARTWITH);
}

void ApplyWinCondition(const json& slotData) {
    const auto ctx = Rando::Context::GetInstance();
    if (SlotInt(slotData, "triforce_hunt").value_or(0) == 0) {
        SetOption(RSK_WINCON, RO_WINCON_DEFEAT_GANON);
        SetOption(RSK_TRIFORCE_HUNT_PIECES_TOTAL, 0);
        ctx->WinCondition(RO_WINCON_DEFEAT_GANON);
        return;
    }
    SetOption(RSK_WINCON, RO_WINCON_TRIFORCE_PIECES);
    SetOption(RSK_TRIFORCE_HUNT_PIECES_TOTAL, SlotInt(slotData, "triforce_hunt_pieces_total").value_or(30));
    SetOption(RSK_WINCON_TRIFORCE_COUNT, SlotInt(slotData, "triforce_hunt_pieces_required").value_or(18));
    SetOption(RSK_TRIFORCE_HUNT_PIECES_LOCATION, RO_TRIFORCE_HUNT_LOCATION_ANYWHERE);
    ctx->WinCondition(RO_WINCON_TRIFORCE_PIECES);
}

void ApplyFishAndKeyRings(const json& slotData) {
    const int fish = SlotInt(slotData, "shuffle_fish").value_or(0);
    if (fish == 1 || fish == 3) {
        SetOption(RSK_FISHSANITY_POND_COUNT, 15); // all pond fish
        SetOption(RSK_FISHSANITY_AGE_SPLIT, 1);
    }

    // Key rings: the options say which dungeons have one, the dungeon objects follow like Settings does.
    const auto ctx = Rando::Context::GetInstance();
    const std::pair<Rando::DungeonKey, RandomizerSettingKey> rings[] = {
        { Rando::BOTTOM_OF_THE_WELL, RSK_KEYRINGS_BOTTOM_OF_THE_WELL }, { Rando::FOREST_TEMPLE, RSK_KEYRINGS_FOREST_TEMPLE },
        { Rando::FIRE_TEMPLE, RSK_KEYRINGS_FIRE_TEMPLE },               { Rando::WATER_TEMPLE, RSK_KEYRINGS_WATER_TEMPLE },
        { Rando::SPIRIT_TEMPLE, RSK_KEYRINGS_SPIRIT_TEMPLE },           { Rando::SHADOW_TEMPLE, RSK_KEYRINGS_SHADOW_TEMPLE },
        { Rando::GERUDO_TRAINING_GROUND, RSK_KEYRINGS_GTG },            { Rando::GANONS_CASTLE, RSK_KEYRINGS_GANONS_CASTLE },
    };
    if (ctx->GetOption(RSK_KEYRINGS).Is(RO_KEYRINGS_OFF)) {
        return;
    }
    for (const auto& [dungeon, key] : rings) {
        if (ctx->GetOption(key).Is(RO_KEYRING_FOR_DUNGEON_ON)) {
            ctx->GetDungeon(dungeon)->SetKeyRing();
        }
    }
}

void ApplyTrials(const json& slotData) {
    const auto ctx = Rando::Context::GetInstance();
    ctx->GetTrials()->SkipAll();
    if (SlotInt(slotData, "ganons_trials").value_or(0) == 0) {
        SetOption(RSK_GANONS_TRIALS, RO_GANONS_TRIALS_SKIP);
        SetOption(RSK_TRIAL_COUNT, 0);
        return;
    }
    SetOption(RSK_GANONS_TRIALS, RO_GANONS_TRIALS_SET_NUMBER);
    SetOption(RSK_TRIAL_COUNT, SlotInt(slotData, "ganons_trials_count").value_or(6));
    static const std::pair<const char*, TrialKey> names[] = {
        { "Forest Trial", TK_FOREST_TRIAL }, { "Fire Trial", TK_FIRE_TRIAL },     { "Water Trial", TK_WATER_TRIAL },
        { "Shadow Trial", TK_SHADOW_TRIAL }, { "Spirit Trial", TK_SPIRIT_TRIAL }, { "Light Trial", TK_LIGHT_TRIAL },
    };
    const auto required = slotData.find("required_trials");
    if (required == slotData.end() || !required->is_array()) {
        return;
    }
    for (const json& entry : *required) {
        bool found = false;
        for (const auto& [name, key] : names) {
            if (entry.is_string() && entry.get<std::string>() == name) {
                ctx->GetTrial(key)->SetAsRequired();
                found = true;
            }
        }
        if (!found) {
            SPDLOG_ERROR("[Archipelia] unknown trial in required_trials: {}", entry.dump());
        }
    }
}

void ApplyTricksAndExclusions(const json& slotData) {
    const auto ctx = Rando::Context::GetInstance();
    ctx->ResetTrickOptions();
    if (SlotInt(slotData, "enable_all_tricks").value_or(0) != 0) {
        for (int trick = 0; trick < RT_MAX; trick++) {
            ctx->GetTrickOption(static_cast<RandomizerTrick>(trick)).Set(RO_GENERIC_ON);
        }
    } else if (const auto tricks = slotData.find("tricks_in_logic"); tricks != slotData.end() && tricks->is_array()) {
        const auto& settings = Rando::Settings::GetInstance();
        for (const json& name : *tricks) {
            const int trick = name.is_string() ? settings->GetRandomizerTrickByName(name.get<std::string>()) : -1;
            if (trick == -1) {
                SPDLOG_WARN("[Archipelia] trick {} is not known to this build", name.dump());
                continue;
            }
            ctx->GetTrickOption(static_cast<RandomizerTrick>(trick)).Set(RO_GENERIC_ON);
        }
    }
    // The in game "excluded locations" of a previous seed must not leak into this one.
    for (int rc = 1; rc < RC_MAX; rc++) {
        ctx->GetItemLocation(rc)->SetExcludedOption(RO_GENERIC_OFF);
    }
}

} // namespace

bool ApplyOptions(const ApSnapshot& snapshot, [[maybe_unused]] std::string* error) {
    const json& slotData = snapshot.slotData;
    ResetOptionsToDefault();
    ForceOffUnknownOptions();
    ApplyRules(slotData);
    ApplyStartingAgeAndZelda(slotData);
    ApplyBossKeyAndSoul(slotData);
    ApplyWinCondition(slotData);
    ApplyFishAndKeyRings(slotData);
    ApplyTrials(slotData);
    ApplyTricksAndExclusions(slotData);

    for (const std::string& key : ApNames::UnmappedSlotKeys()) {
        if (slotData.contains(key)) {
            SPDLOG_WARN("[Archipelia] slot_data {} = {} has no 9.3.1 equivalent, ignored", key, slotData[key].dump());
        }
    }
    return true;
}

} // namespace Detail
} // namespace ApSeedBuilder
} // namespace Archipelia
