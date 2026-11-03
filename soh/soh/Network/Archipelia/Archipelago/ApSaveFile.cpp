// Archipelia: the "archipelia" SaveManager section of the Archipelago server mode (port plan, batch B3). Binding,
// hooks and the public API are in ApSave.cpp.
//
// Behaviour reference: jeromkiller/Shipwright_archipellago (Harkipellago), soh/soh/Network/Archipelago/. No code is
// copied from it.
#include "ApSave.h"
#include "ApSaveState.h"

#include <algorithm>
#include <utility>

#include <spdlog/spdlog.h>

// nlohmann ADL converters. Must sit in the namespace of the types.
namespace Archipelia {

static void to_json(nlohmann::json& j, const ApForeignInfo& info) {
    j = nlohmann::json{ { "item", info.itemName },
                        { "player", info.player },
                        { "playerName", info.playerName },
                        { "flags", info.flags },
                        { "hintGroup", info.hintGroup } };
}

static void from_json(const nlohmann::json& j, ApForeignInfo& info) {
    info.itemName = j.value("item", std::string());
    info.player = j.value("player", 0);
    info.playerName = j.value("playerName", std::string());
    info.flags = j.value("flags", 0u);
    info.hintGroup = j.value("hintGroup", std::string());
}

static void to_json(nlohmann::json& j, const ApStaticHintTarget& target) {
    j = nlohmann::json{ { "player", target.player },
                        { "playerName", target.playerName },
                        { "game", target.game },
                        { "locationId", target.locationId },
                        { "locationName", target.locationName } };
}

static void from_json(const nlohmann::json& j, ApStaticHintTarget& target) {
    target.player = j.value("player", 0);
    target.playerName = j.value("playerName", std::string());
    target.game = j.value("game", std::string());
    target.locationId = j.value("locationId", int64_t(0));
    target.locationName = j.value("locationName", std::string());
}

namespace ApSave {
namespace detail {

SaveState sState;
std::mutex sMutex;

// Layout of the section data (section "archipelia", version 1):
//   { "bound": true,
//     "state": { "uri", "slotName", "roomSeed", "password", "team", "slot", "lastReceivedIndex",
//                "foreign":     { <AP location name>: { "item", "player", "playerName", "flags", "hintGroup" } },
//                "staticHints": { <hint name>: [ { "player", "playerName", "game", "locationId", "locationName" } ] }
//              } }
// An unbound file writes { "bound": false, "state": {} }: the empty state overwrites whatever a previously loaded file
// left in SaveManager's shared save block.
void SaveArchipeliaSection(const SaveContext& saveContext, int sectionID, bool fullSave) {
    SaveState state;
    {
        std::lock_guard<std::mutex> guard(sMutex);
        state = sState;
    }
    SaveManager::Instance->SaveData("bound", state.bound);
    SaveManager::Instance->SaveStruct("state", [&]() {
        if (!state.bound) {
            return;
        }
        SaveManager::Instance->SaveData("uri", state.uri);
        SaveManager::Instance->SaveData("slotName", state.slotName);
        SaveManager::Instance->SaveData("roomSeed", state.roomSeed);
        SaveManager::Instance->SaveData("password", state.password);
        SaveManager::Instance->SaveData("team", state.team);
        SaveManager::Instance->SaveData("slot", state.slot);
        SaveManager::Instance->SaveData("lastReceivedIndex", state.lastReceivedIndex);
        SaveManager::Instance->SaveData("foreign", state.foreign);
        SaveManager::Instance->SaveData("staticHints", state.staticHints);
    });
}

void LoadArchipeliaSection() {
    SaveState state;
    bool bound = false;
    SaveManager::Instance->LoadData("bound", bound, false);
    if (bound) {
        try {
            SaveManager::Instance->LoadStruct("state", [&]() {
                SaveManager::Instance->LoadData("uri", state.uri);
                SaveManager::Instance->LoadData("slotName", state.slotName);
                SaveManager::Instance->LoadData("roomSeed", state.roomSeed);
                SaveManager::Instance->LoadData("password", state.password);
                SaveManager::Instance->LoadData("team", state.team, -1);
                SaveManager::Instance->LoadData("slot", state.slot, -1);
                SaveManager::Instance->LoadData("lastReceivedIndex", state.lastReceivedIndex, 0);
                SaveManager::Instance->LoadData("foreign", state.foreign);
                SaveManager::Instance->LoadData("staticHints", state.staticHints);
            });
            for (auto& [locationName, info] : state.foreign) {
                info.locationName = locationName;
            }
            state.lastReceivedIndex = std::max(state.lastReceivedIndex, 0);
            state.bound = !state.slotName.empty();
        } catch (const std::exception& e) {
            SPDLOG_ERROR("Archipelia: unreadable save section, loading the file unbound: {}", e.what());
            state = SaveState();
        }
    }
    std::lock_guard<std::mutex> guard(sMutex);
    sState = std::move(state);
}

} // namespace detail
} // namespace ApSave
} // namespace Archipelia
