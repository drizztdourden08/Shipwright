// Archipelia: save section and slot binding of the Archipelago server mode (port plan, batch B3).
//
// Behaviour reference: jeromkiller/Shipwright_archipellago (Harkipellago), soh/soh/Network/Archipelago/. No code is
// copied from it. The section format is documented in ApSaveFile.cpp.
//
// Flow:
//   * SaveManager init function: every InitFile resets the state to unbound.
//   * SaveManager load function: fills the state from the "archipelia" section (no section: stays unbound).
//   * OnLoadGame: when the file is unbound and a seed built by ApSeedBuilder is pending and its hash equals the hash of
//     the loaded Randomizer file, the file is bound to that room and its section is written at once. A file that is
//     already bound drops the pending seed (the player chose an existing AP file). Then
//     ShipInit::Init("IS_ARCHIPELIA") lets everything keyed on ApSave::IsBound() register or unregister.
//   * First OnPlayerUpdate of a bound file: check the running connection against the save, or auto connect.
//   * onSlotConnected: refuses a room seed or slot name that differs from the save.
//   * The password is stored in the save (plain text, like the CVar) and is never logged.
#include "ApSave.h"
#include "ApSaveState.h"

#include <algorithm>
#include <mutex>
#include <utility>

#include <libultraship/bridge/consolevariablebridge.h>
#include <spdlog/spdlog.h>

#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/randomizer/SeedContext.h"
#include "soh/Network/Archipelia/Archipelago/ApClient.h"
#include "soh/Network/Archipelia/Options/ApCVars.h"
#include "soh/SaveManager.h"
#include "soh/ShipInit.hpp"

extern "C" {
#include <z64.h>
#include "variables.h"
}

namespace Archipelia {
namespace ApSave {
namespace {

using detail::kSectionName;
using detail::kSectionVersion;
using detail::SaveState;
using detail::sMutex;
using detail::sState;

bool sGameLoaded = false; // a file is in play (between OnLoadGame and OnExitGame)
bool sJustLoaded = false; // the first OnPlayerUpdate after the load is still to come
std::string sStatus;
int sSectionId = -1;

void InitSaveState(bool isDebug) {
    {
        std::lock_guard<std::mutex> guard(sMutex);
        sState = SaveState();
    }
    sStatus.clear();
    sJustLoaded = false;
}

// ---------------------------------------------------------------------------------------------------------------------
// Binding
// ---------------------------------------------------------------------------------------------------------------------

const char* HintGroupFor(unsigned flags) {
    if (flags & (AP_FLAG_PROGRESSION | AP_FLAG_TRAP)) {
        return "Progress Item"; // traps are presented as progression, like the foreign item models
    }
    if (flags & AP_FLAG_USEFUL) {
        return "Useful Item";
    }
    return "Junk";
}

// Binds the file that was just loaded when it is the Randomizer file made from the pending seed.
bool BindToPending(int32_t fileNum) {
    if (!ApSeedBuilder::HasPending() || gSaveContext.ship.quest.id != QUEST_RANDOMIZER) {
        return false;
    }
    if (Rando::Context::GetInstance()->hashIconIndexes != ApSeedBuilder::PendingHash()) {
        return false;
    }
    const ApSnapshot* snapshot = ApSeedBuilder::PendingSnapshot();
    if (snapshot == nullptr || snapshot->slotName.empty()) {
        return false;
    }

    SaveState state;
    state.bound = true;
    state.uri = snapshot->uri.empty() ? std::string(CVarGetString(CVAR_AP_SERVER_ADDRESS, AP_DEFAULT_SERVER_ADDRESS))
                                      : snapshot->uri;
    state.slotName = snapshot->slotName;
    state.roomSeed = snapshot->roomSeed;
    state.password = CVarGetString(CVAR_AP_PASSWORD, "");
    state.team = snapshot->team;
    state.slot = snapshot->slot;
    state.lastReceivedIndex = 0;
    for (const auto& [locationName, scout] : snapshot->scouts) {
        if (scout.player == snapshot->slot) {
            continue; // our own item: the Rando placement holds it
        }
        ApForeignInfo info;
        info.locationName = locationName;
        info.itemName = scout.itemName;
        info.player = scout.player;
        info.playerName = scout.playerName;
        info.flags = scout.flags;
        info.hintGroup = HintGroupFor(scout.flags);
        state.foreign[locationName] = std::move(info);
    }
    state.staticHints = snapshot->staticHints;

    {
        std::lock_guard<std::mutex> guard(sMutex);
        sState = std::move(state);
    }
    ApSeedBuilder::ClearPending(); // invalidates snapshot
    SPDLOG_INFO("Archipelia: file {} bound to slot \"{}\" ({} foreign locations)", fileNum + 1, sState.slotName,
                sState.foreign.size());
    if (sSectionId >= 0) {
        SaveManager::Instance->SaveSection(fileNum, sSectionId, true);
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Connection checks
// ---------------------------------------------------------------------------------------------------------------------

// Empty when the connection fits the save, otherwise the reason.
std::string DescribeMismatch(const std::string& roomSeed, const std::string& slotName) {
    if (!roomSeed.empty() && roomSeed != sState.roomSeed) {
        return "Wrong room: this save was made in another Archipelago room (slot \"" + sState.slotName + "\").";
    }
    if (slotName != sState.slotName) {
        return "Wrong slot: this save belongs to slot \"" + sState.slotName + "\", not \"" + slotName + "\".";
    }
    return std::string();
}

void ReportMismatch(const std::string& message) {
    sStatus = message;
    SPDLOG_WARN("Archipelia: {}", message);
    ApClient::GetInstance().AddConsoleMessage(message, ApTextColor::Error);
}

bool OnSlotConnected(const std::string& roomSeed, const std::string& slotName, int team, int slot) {
    if (!IsBound()) {
        return true; // connected from the title screen or into a file that is not an AP file
    }
    const std::string mismatch = DescribeMismatch(roomSeed, slotName);
    if (!mismatch.empty()) {
        ReportMismatch(mismatch);
        return false;
    }
    sStatus.clear();
    return true;
}

// The snapshot is complete: take over a changed address of the same room, so the next auto connect uses it.
void OnSnapshotReady() {
    if (!IsBound()) {
        return;
    }
    const ApSnapshot& snapshot = ApClient::GetInstance().GetSnapshot();
    if (snapshot.roomSeed == sState.roomSeed && !snapshot.uri.empty() && snapshot.uri != sState.uri) {
        std::lock_guard<std::mutex> guard(sMutex);
        sState.uri = snapshot.uri; // written with the next save of the file
    }
}

// First frame of a bound file: a running connection must fit the save, otherwise reconnect on our own.
void ConnectAfterLoad() {
    ApClient& client = ApClient::GetInstance();
    if (client.IsSlotConnected()) {
        const ApSnapshot& snapshot = client.GetSnapshot();
        const std::string mismatch = DescribeMismatch(snapshot.roomSeed, snapshot.slotName);
        if (!mismatch.empty()) {
            ReportMismatch(mismatch);
            client.Disconnect();
        }
        return;
    }
    if (client.GetState() == ApState::Connecting || CVarGetInteger(CVAR_AP_AUTO_CONNECT, 1) == 0) {
        return;
    }
    std::string uri = sState.uri.empty() ? std::string(CVarGetString(CVAR_AP_SERVER_ADDRESS, AP_DEFAULT_SERVER_ADDRESS))
                                         : sState.uri;
    SPDLOG_INFO("Archipelia: connecting to {} as \"{}\"", uri, sState.slotName);
    if (!client.Connect(uri, sState.slotName, sState.password)) {
        sStatus = client.GetError();
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Hooks
// ---------------------------------------------------------------------------------------------------------------------

void HandleLoadGame(int32_t fileNum) {
    sGameLoaded = true;
    sStatus.clear();
    if (!sState.bound) {
        BindToPending(fileNum);
    } else {
        ApSeedBuilder::ClearPending(); // an existing AP file was chosen: the room is that file's, not a prepared seed's
    }
    sJustLoaded = sState.bound;
    ShipInit::Init("IS_ARCHIPELIA");
}

void HandleExitGame(int32_t fileNum) {
    sGameLoaded = false;
    sJustLoaded = false;
    ShipInit::Init("IS_ARCHIPELIA");
}

void HandlePlayerUpdate() {
    if (!sJustLoaded) {
        return;
    }
    sJustLoaded = false;
    ConnectAfterLoad();
}

// Runs at boot and again from ShipInit::Init("IS_ARCHIPELIA"). Only the part that depends on IsBound() is redone. The
// OnLoadGame and OnExitGame hooks are registered once and plainly, because this function runs from inside them.
void InitArchipeliaSave() {
    static bool registered = false;
    if (!registered) {
        registered = true;
        SaveManager::Instance->AddInitFunction(InitSaveState);
        sSectionId = SaveManager::Instance->AddSaveFunction(
            kSectionName, kSectionVersion, detail::SaveArchipeliaSection, true, SECTION_PARENT_NONE);
        SaveManager::Instance->AddLoadFunction(kSectionName, kSectionVersion, detail::LoadArchipeliaSection);
        GameInteractor::Instance->RegisterGameHook<GameInteractor::OnLoadGame>(HandleLoadGame);
        GameInteractor::Instance->RegisterGameHook<GameInteractor::OnExitGame>(HandleExitGame);
    }
    COND_HOOK(OnPlayerUpdate, IsBound(), HandlePlayerUpdate);
}

RegisterShipInitFunc sInitFunc(InitArchipeliaSave, { "IS_ARCHIPELIA" });

} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------------------------------------------------

bool IsBound() {
    return sGameLoaded && sState.bound;
}

int LastReceivedIndex() {
    return IsBound() ? sState.lastReceivedIndex : 0;
}

void SetLastReceivedIndex(int index) {
    if (!IsBound()) {
        return;
    }
    std::lock_guard<std::mutex> guard(sMutex);
    sState.lastReceivedIndex = std::max(index, 0); // saved with the next save of the file, like the items it counts
}

const ApForeignInfo* ForeignInfo(const std::string& locationName) {
    if (!IsBound()) {
        return nullptr;
    }
    const auto it = sState.foreign.find(locationName);
    return it == sState.foreign.end() ? nullptr : &it->second;
}

const std::string& Uri() {
    return sState.uri;
}

const std::string& SlotName() {
    return sState.slotName;
}

const std::string& RoomSeed() {
    return sState.roomSeed;
}

const std::map<std::string, std::vector<ApStaticHintTarget>>& StaticHints() {
    return sState.staticHints;
}

const std::string& StatusText() {
    return sStatus;
}

void FillBridge(ApBridgeCallbacks& bridge) {
    bridge.onSlotConnected = OnSlotConnected;
    bridge.onSnapshotReady = OnSnapshotReady;
}

} // namespace ApSave
} // namespace Archipelia
