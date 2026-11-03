// Archipelia: foreign static hints and gossip stones.
//
// The wording rules (clarity, groups, "for <player>") follow GetApItemHint / GetApLocationHint of the community client
// jeromkiller/Shipwright_archipellago (Harkipellago). The hints themselves are HINT_TYPE_MESSAGE hints, so the rando
// save stores them as final strings and a reloaded file needs no snapshot.

#include "ApHints.h"

#include <algorithm>
#include <map>
#include <vector>

#include <spdlog/spdlog.h>

#include "ApNames.h"
#include "ApSeedBuilder.h"
#include "soh/Enhancements/custom-message/CustomMessageManager.h"
#include "soh/Enhancements/randomizer/3drando/hints.hpp"
#include "soh/Enhancements/randomizer/SeedContext.h"
#include "soh/Enhancements/randomizer/hint.h"
#include "soh/Enhancements/randomizer/rng.h"
#include "soh/Enhancements/randomizer/static_data.h"

namespace Archipelia {
namespace ApHints {

namespace {

using Rando::StaticData;

CustomMessage Plain(const std::string& text) {
    return CustomMessage(text, text, text);
}

// "#" marks a colored span, one color per pair.
CustomMessage Colored(const std::string& text, const std::vector<std::string>& colors) {
    return CustomMessage(text, text, text, colors);
}

CustomMessage Template(RandomizerHintTextKey key) {
    return StaticData::hintTextTable[key].GetHintMessage();
}

uint8_t Clarity() {
    return Rando::Context::GetInstance()->GetOption(RSK_HINT_CLARITY).Get();
}

// A random group of the game that holds the member, never the catch-all ones. Empty when there is none.
std::string PickGroup(const std::map<std::string, ApGroupMap>& groupsByGame, const std::string& game,
                      const std::string& member) {
    const auto games = groupsByGame.find(game);
    if (games == groupsByGame.end()) {
        return "";
    }
    std::vector<std::string> candidates;
    for (const auto& [name, members] : games->second) {
        if (name == "Everything" || name == "Everywhere") {
            continue;
        }
        if (std::find(members.begin(), members.end(), member) != members.end()) {
            candidates.push_back(name);
        }
    }
    if (candidates.empty()) {
        return "";
    }
    return candidates[Random(0, static_cast<uint32_t>(candidates.size()))];
}

const char* ClassName(unsigned flags) {
    if (flags & (AP_FLAG_PROGRESSION | AP_FLAG_TRAP)) {
        return "Progress Item";
    }
    return (flags & AP_FLAG_USEFUL) ? "Item" : "Junk";
}

ApStaticHintTarget TargetOfScout(const ApSnapshot& snapshot, const ApScout& scout) {
    ApStaticHintTarget target;
    target.player = snapshot.slot;
    target.playerName = snapshot.alias.empty() ? snapshot.slotName : snapshot.alias;
    target.game = kApGameName;
    target.locationId = scout.locationId;
    target.locationName = scout.locationName;
    return target;
}

// ---------------------------------------------------------------------------------------------------------------------
// Static hints
// ---------------------------------------------------------------------------------------------------------------------

std::string TargetText(const ApSnapshot& snapshot, const std::vector<ApStaticHintTarget>& targets, size_t index) {
    return index < targets.size() ? LocationText(snapshot, targets[index]) : "an unknown place";
}

std::vector<CustomMessage> BuildChildAltar(const ApSnapshot& snapshot, const std::vector<ApStaticHintTarget>& targets) {
    const auto ctx = Rando::Context::GetInstance();
    CustomMessage message = Template(RHT_CHILD_ALTAR_STONES);
    message.InsertNames({ Plain(TargetText(snapshot, targets, 0)), Plain(TargetText(snapshot, targets, 1)),
                          Plain(TargetText(snapshot, targets, 2)) });
    if (ctx->GetOption(RSK_DOOR_OF_TIME).Is(RO_DOOROFTIME_OPEN)) {
        message += Template(RHT_CHILD_ALTAR_TEXT_END_DOTOPEN);
    } else if (ctx->GetOption(RSK_DOOR_OF_TIME).Is(RO_DOOROFTIME_SONGONLY)) {
        message += Template(RHT_CHILD_ALTAR_TEXT_END_DOTSONGONLY);
    } else {
        message += Template(RHT_CHILD_ALTAR_TEXT_END_DOTCLOSED);
    }
    return { message };
}

std::vector<CustomMessage> BuildAdultAltar(const ApSnapshot& snapshot, const std::vector<ApStaticHintTarget>& targets) {
    CustomMessage message = Template(RHT_ADULT_ALTAR_MEDALLIONS);
    std::vector<CustomMessage> names;
    for (size_t i = 0; i < 6; i++) {
        names.push_back(Plain(TargetText(snapshot, targets, i)));
    }
    message.InsertNames(names);
    // The same composition Hint::GetHintMessage does for HINT_TYPE_ALTAR_ADULT, frozen with the options of this seed.
    message += Rando::Hint::GetBridgeReqsText() + Rando::Hint::GetGanonBossKeyText() +
               Rando::Hint::GetGanonsSoulText() + Rando::Hint::GetWinconText() + Template(RHT_ADULT_ALTAR_TEXT_END);
    return { message };
}

// Message ids are the ones BuildGanondorfHint reads: 0 Light Arrows only, 1 Master Sword only, 2 both.
std::vector<CustomMessage> BuildGanondorf(const ApSnapshot& snapshot, const std::vector<ApStaticHintTarget>& targets) {
    const auto ctx = Rando::Context::GetInstance();
    const std::string arrows = TargetText(snapshot, targets, 0);
    const std::string sword = TargetText(snapshot, targets, 1);
    std::vector<CustomMessage> messages;
    CustomMessage laOnly = Template(RHT_GANONDORF_HINT_LA_ONLY);
    laOnly.InsertNames({ Plain(arrows) });
    messages.push_back(laOnly);
    if (ctx->GetOption(RSK_SHUFFLE_MASTER_SWORD) && ctx->GetOption(RSK_STARTING_MASTER_SWORD).Is(RO_GENERIC_OFF)) {
        CustomMessage msOnly = Template(RHT_GANONDORF_HINT_MS_ONLY);
        msOnly.InsertNames({ Plain(sword) });
        CustomMessage both = Template(RHT_GANONDORF_HINT_LA_AND_MS);
        both.InsertNames({ Plain(arrows), Plain(sword) });
        messages.push_back(msOnly);
        messages.push_back(both);
    }
    return messages;
}

// Any other static hint: the game's own text keys with the target in place of the area.
std::vector<CustomMessage> BuildGeneric(const ApSnapshot& snapshot, RandomizerHint hint,
                                        const std::vector<ApStaticHintTarget>& targets) {
    std::vector<CustomMessage> messages;
    const auto info = StaticData::staticHintInfoMap.find(hint);
    if (info == StaticData::staticHintInfoMap.end()) {
        return messages;
    }
    for (const RandomizerHintTextKey key : info->second.hintKeys) {
        CustomMessage message = Template(key);
        std::vector<CustomMessage> names;
        for (size_t i = 0; i < std::max<size_t>(targets.size(), 1); i++) {
            names.push_back(Plain(TargetText(snapshot, targets, i)));
        }
        message.InsertNames(names);
        messages.push_back(message);
    }
    return messages;
}

void BuildStaticHints(const ApSnapshot& snapshot) {
    const auto ctx = Rando::Context::GetInstance();
    for (const auto& [name, targets] : snapshot.staticHints) {
        const auto found = StaticData::hintNameToEnum.find(name);
        if (found == StaticData::hintNameToEnum.end()) {
            SPDLOG_ERROR("[Archipelia] static hint '{}' is unknown to this build", name);
            continue;
        }
        const auto hint = static_cast<RandomizerHint>(found->second);
        std::vector<CustomMessage> messages;
        switch (hint) {
            case RH_ALTAR_CHILD:
                messages = BuildChildAltar(snapshot, targets);
                break;
            case RH_ALTAR_ADULT:
                messages = BuildAdultAltar(snapshot, targets);
                break;
            case RH_GANONDORF_HINT:
                messages = BuildGanondorf(snapshot, targets);
                break;
            default:
                messages = BuildGeneric(snapshot, hint, targets);
                break;
        }
        if (messages.empty()) {
            SPDLOG_ERROR("[Archipelia] static hint '{}' has no text in this build", name);
            continue;
        }
        ctx->AddHint(hint, Rando::Hint(hint, messages));
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Gossip stones
// ---------------------------------------------------------------------------------------------------------------------

void BuildStoneHints(const ApSnapshot& snapshot) {
    const auto ctx = Rando::Context::GetInstance();
    if (ctx->GetOption(RSK_GOSSIP_STONE_HINTS).Is(RO_GOSSIP_STONES_NONE)) {
        return;
    }
    // Locations of this world holding something that matters to somebody. std::map keeps the order deterministic.
    std::vector<const ApScout*> pool;
    for (const auto& [name, scout] : snapshot.scouts) {
        if (scout.flags & (AP_FLAG_PROGRESSION | AP_FLAG_USEFUL)) {
            pool.push_back(&scout);
        }
    }
    Shuffle(pool);

    size_t next = 0;
    for (const RandomizerCheck stone : StaticData::GetGossipStoneLocations()) {
        const auto hintOfStone = StaticData::gossipStoneCheckToHint.find(stone);
        if (hintOfStone == StaticData::gossipStoneCheckToHint.end()) {
            continue;
        }
        CustomMessage message = Plain("They say that this stone has nothing to tell.");
        if (next < pool.size()) {
            const ApScout& scout = *pool[next++];
            const std::string text = "They say that #" + ItemText(snapshot, scout) + "# can be found at #" +
                                     LocationText(snapshot, TargetOfScout(snapshot, scout)) + "#.";
            message = Colored(text, { QM_RED, QM_GREEN });
        }
        ctx->AddHint(hintOfStone->second, Rando::Hint(hintOfStone->second, std::vector<CustomMessage>{ message }));
        ctx->GetItemLocation(stone)->SetPlacedItem(RG_HINT);
    }
}

} // namespace

std::string ItemText(const ApSnapshot& snapshot, const ApScout& scout) {
    std::string text;
    switch (Clarity()) {
        case RO_HINT_CLARITY_CLEAR:
            text = scout.itemName;
            break;
        case RO_HINT_CLARITY_AMBIGUOUS:
            text = PickGroup(snapshot.itemGroups, scout.itemGame, scout.itemName);
            if (text.empty()) {
                text = ClassName(scout.flags);
            }
            break;
        default:
            text = ClassName(scout.flags);
            break;
    }
    text = ApNames::SanitizeName(text);
    if (scout.player != snapshot.slot) {
        text += " for " + ApNames::SanitizeName(scout.playerName);
    }
    return text;
}

std::string LocationText(const ApSnapshot& snapshot, const ApStaticHintTarget& target) {
    std::string place = "world";
    switch (Clarity()) {
        case RO_HINT_CLARITY_CLEAR:
            place = target.locationName;
            break;
        case RO_HINT_CLARITY_AMBIGUOUS: {
            const std::string group = PickGroup(snapshot.locationGroups, target.game, target.locationName);
            place = group.empty() ? "world" : group;
            break;
        }
        default:
            break;
    }
    return ApNames::PossessiveName(target.playerName) + " " + ApNames::SanitizeName(place);
}

void BuildHints(const ApSnapshot& snapshot) {
    BuildStaticHints(snapshot);
    BuildStoneHints(snapshot);
    // Fills what is not set yet: altars without the option, the Ganondorf joke, hints of this world (scrubs, Skulltula
    // people, Dampe...). Hints already added above are kept.
    CreateStaticHints();
}

} // namespace ApHints
} // namespace Archipelia
