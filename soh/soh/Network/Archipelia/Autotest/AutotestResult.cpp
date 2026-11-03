// Archipelia autotest: what the result file reports (AUTOTEST.md, "Result"), except stage, error and time.
//
// Received items: ApClient hands every ReceivedItems packet (full resend on reconnect included) to
// ApBridgeCallbacks::onItemsReceived. InstallReceivedTap puts Tap in front of the installed callback (ApGameBridge's),
// records the items by server index and forwards the call unchanged. An item counts as given when its index is below
// ApSave::LastReceivedIndex(), which ApGameBridgeItems moves only after the give is confirmed.
//
// Watch items: a few AP item names are checked against the save context (the in-game effect). Any other name falls
// back to "received and given".
#include "Autotest.h"

#include <map>

#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Network/Archipelia/Archipelago/ApClient.h"
#include "soh/Network/Archipelia/Lobby/LobbyMode.h"

extern "C" {
#include <z64.h>
#include "macros.h"
#include "variables.h"
}

namespace Archipelia::Autotest {

namespace {

void (*sForward)(const std::vector<ApReceivedItem>& items) = nullptr; // the callback we wrapped
std::map<int, ApReceivedItem> sReceived;                             // server index -> item

void Tap(const std::vector<ApReceivedItem>& items) {
    for (const ApReceivedItem& item : items) {
        if (item.index >= 0) {
            sReceived[item.index] = item;
        }
    }
    if (sForward != nullptr) {
        sForward(items);
    }
}

bool IsGiven(int index) {
    return index < ApSave::LastReceivedIndex();
}

struct WatchState {
    bool has = false;
    std::string detail;
};

std::string ItemSlotText(uint8_t value, uint8_t a, const char* aName, uint8_t b, const char* bName) {
    if (value == a) {
        return aName;
    }
    if (value == b) {
        return bName;
    }
    return value == ITEM_NONE ? "ITEM_NONE" : std::to_string(value);
}

WatchState WatchFromReceived(const std::string& name) {
    for (const auto& [index, item] : sReceived) {
        if (item.itemName == name && IsGiven(index)) {
            return { true, "received list: index " + std::to_string(index) + " given" };
        }
    }
    for (const auto& [index, item] : sReceived) {
        if (item.itemName == name) {
            return { false, "received list: index " + std::to_string(index) + " not given yet" };
        }
    }
    return { false, "not in the received list" };
}

WatchState Watch(const std::string& name) {
    if (!GameInteractor::IsSaveLoaded()) {
        return { false, "no save loaded" };
    }
    if (name == "Progressive Hookshot" || name == "Hookshot" || name == "Longshot") {
        const uint8_t value = INV_CONTENT(ITEM_HOOKSHOT);
        return { value == ITEM_HOOKSHOT || value == ITEM_LONGSHOT,
                 "INV_CONTENT(ITEM_HOOKSHOT)=" +
                     ItemSlotText(value, ITEM_HOOKSHOT, "ITEM_HOOKSHOT", ITEM_LONGSHOT, "ITEM_LONGSHOT") };
    }
    if (name == "Progressive Ocarina" || name == "Fairy Ocarina" || name == "Ocarina of Time") {
        const uint8_t value = INV_CONTENT(ITEM_OCARINA_FAIRY);
        return { value == ITEM_OCARINA_FAIRY || value == ITEM_OCARINA_TIME,
                 "INV_CONTENT(ITEM_OCARINA_FAIRY)=" + ItemSlotText(value, ITEM_OCARINA_FAIRY, "ITEM_OCARINA_FAIRY",
                                                                   ITEM_OCARINA_TIME, "ITEM_OCARINA_TIME") };
    }
    if (name == "Progressive Strength Upgrade") {
        const int value = CUR_UPG_VALUE(UPG_STRENGTH);
        return { value > 0, "CUR_UPG_VALUE(UPG_STRENGTH)=" + std::to_string(value) };
    }
    if (name == "Bomb Bag" || name == "Progressive Bomb Bag") {
        const int value = CUR_UPG_VALUE(UPG_BOMB_BAG);
        return { value > 0, "CUR_UPG_VALUE(UPG_BOMB_BAG)=" + std::to_string(value) };
    }
    if (name == "Kokiri Sword") {
        const bool owned = CHECK_OWNED_EQUIP(EQUIP_TYPE_SWORD, EQUIP_INV_SWORD_KOKIRI) != 0;
        return { owned, std::string("CHECK_OWNED_EQUIP(EQUIP_TYPE_SWORD, EQUIP_INV_SWORD_KOKIRI)=") +
                            (owned ? "true" : "false") };
    }
    return WatchFromReceived(name);
}

} // namespace

void InstallReceivedTap() {
    ApClient& client = ApClient::GetInstance();
    ApBridgeCallbacks bridge = client.GetBridge();
    if (bridge.onItemsReceived == Tap || bridge.onItemsReceived == nullptr) {
        return; // already ours, or ApGameBridge has not installed its set yet
    }
    sForward = bridge.onItemsReceived;
    bridge.onItemsReceived = Tap;
    client.SetBridge(bridge);
}

Json BuildResult(const Config& config) {
    const ApClient& client = ApClient::GetInstance();
    const ApSnapshot& snapshot = client.GetSnapshot();
    const Lobby::LobbyView view = Lobby::LobbyMode::State();

    Json result = Json::object();
    result["lobbyPhase"] = config.mode == "lobby" ? Lobby::ToString(view.phase) : "Idle";
    switch (ArchipeliaService::GetInstance().GetStatus()) {
        case Status::Connecting:
            result["apStatus"] = "Connecting";
            break;
        case Status::Connected:
            result["apStatus"] = "Connected";
            break;
        case Status::Failed:
            result["apStatus"] = "Failed";
            break;
        case Status::Disconnected:
        default:
            result["apStatus"] = "Disconnected";
            break;
    }
    result["slot"] = snapshot.slotName.empty() ? config.slot : snapshot.slotName;
    result["team"] = client.GetTeam();
    result["slotId"] = client.GetSlot();
    result["room"] = { { "address", snapshot.uri.empty() ? view.roomAddress : snapshot.uri },
                       { "seed", snapshot.roomSeed } };
    result["lastReceivedIndex"] = ApSave::LastReceivedIndex();

    Json received = Json::array();
    for (const auto& [index, item] : sReceived) {
        received.push_back({ { "index", index },
                             { "item", item.itemName },
                             { "from", item.playerName.empty() ? client.GetPlayerAlias(item.player) : item.playerName },
                             { "given", IsGiven(index) } });
    }
    result["received"] = std::move(received);

    Json watch = Json::object();
    for (const std::string& name : config.watchItems) {
        const WatchState state = Watch(name);
        watch[name] = { { "has", state.has }, { "detail", state.detail } };
    }
    result["watch"] = std::move(watch);
    // Our locations the server knows as checked (sent by us, or collected elsewhere), as ApClient keeps them.
    result["checksSent"] = snapshot.checkedLocations.size();
    result["checksSentNames"] = Json(snapshot.checkedLocations); // std::set<std::string>, so sorted
    const Json actions = ActionsResult(); // named: items() of a temporary would dangle
    for (const auto& entry : actions.items()) {
        result[entry.key()] = entry.value();
    }
    const Json fileSelect = FileSelectResult();
    for (const auto& entry : fileSelect.items()) {
        result[entry.key()] = entry.value();
    }
    const Json importYaml = ImportYamlResult();
    for (const auto& entry : importYaml.items()) {
        result[entry.key()] = entry.value();
    }
    return result;
}

} // namespace Archipelia::Autotest
