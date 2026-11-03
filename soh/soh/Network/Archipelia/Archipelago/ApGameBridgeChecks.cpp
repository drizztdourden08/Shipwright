// Archipelia: location checks of the Archipelago server mode (port plan, batch B4).
//
//   * Sending: OnRandoSetCheckStatus (collected or saved) -> ApClient::SendLocationChecks. On every connect all
//     locations the file has obtained are sent again (ResendObtainedChecks); ApClient skips what the server knows.
//   * External checks: a location checked on the server (another player's release or !collect) is opened in the game.
//     Flags are set with the public C API, the same way Anchor applies a check state; the rando hook handlers then
//     queue the check and give the local item. A location that holds a foreign item is marked collected first, so
//     the rando handlers skip it and nothing is given.
//
// Behaviour reference: jeromkiller/Shipwright_archipellago (Harkipellago). No code is copied from it.
#include "ApGameBridge.h"

#include <deque>
#include <set>

#include <spdlog/spdlog.h>

#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/game-interactor/GameInteractor_Hooks.h"
#include "soh/Enhancements/randomizer/SeedContext.h"
#include "soh/Enhancements/randomizer/randomizer_check_tracker.h"
#include "soh/Enhancements/randomizer/static_data.h"
#include "soh/Network/Archipelia/Archipelago/ApClient.h"
#include "soh/Network/Archipelia/Archipelago/ApSave.h"

extern "C" {
#include <z64.h>
#include "functions.h"
#include "macros.h"
#include "variables.h"
extern PlayState* gPlayState;
}

namespace Archipelia {
namespace ApGameBridge {
namespace {

bool sApplyingExternal = false; // check status changes made by us are not reported back to the server
std::deque<std::string> sExternal;
std::set<std::string> sExternalQueued;

constexpr int kExternalPerFrame = 4;

// Checks that lock other checks behind them. They are given directly instead of through a flag, because setting the
// flag would let the hook handlers skip the locked checks (ocarina -> Song of Time, iron boots -> Sheik in Ice Cavern,
// master sword -> gift from Rauru). The forest temple bow chest would spawn a second chest during the Stalfos fight.
bool IsSpecialCheck(RandomizerCheck rc) {
    return rc == RC_HF_OCARINA_OF_TIME_ITEM || rc == RC_ICE_CAVERN_IRON_BOOTS_CHEST ||
           rc == RC_FOREST_TEMPLE_BOW_CHEST || rc == RC_TOT_MASTER_SWORD;
}

void SetFlagsFor(Rando::Location* loc) {
    const Rando::SpoilerCollectionCheck check = loc->GetCollectionCheck();
    const bool sameScene = gPlayState != nullptr && check.scene == gPlayState->sceneNum;
    switch (check.type) {
        case SPOILER_CHK_CHEST:
            if (sameScene) {
                Flags_SetTreasure(gPlayState, check.flag);
            } else {
                gSaveContext.sceneFlags[check.scene].chest |= 1 << check.flag;
                GameInteractor_ExecuteOnSceneFlagSet(check.scene, FLAG_SCENE_TREASURE, check.flag);
            }
            break;
        case SPOILER_CHK_COLLECTABLE:
            if (sameScene) {
                Flags_SetCollectible(gPlayState, check.flag);
            } else {
                gSaveContext.sceneFlags[check.scene].collect |= 1 << check.flag;
                GameInteractor_ExecuteOnSceneFlagSet(check.scene, FLAG_SCENE_COLLECTIBLE, check.flag);
            }
            break;
        case SPOILER_CHK_RANDOMIZER_INF:
            Flags_SetRandomizerInf(static_cast<RandomizerInf>(check.flag));
            break;
        case SPOILER_CHK_EVENT_CHK_INF:
            Flags_SetEventChkInf(check.flag);
            break;
        case SPOILER_CHK_ITEM_GET_INF:
            Flags_SetItemGetInf(check.flag);
            break;
        case SPOILER_CHK_INF_TABLE:
            Flags_SetInfTable(check.flag);
            break;
        case SPOILER_CHK_GOLD_SKULLTULA:
            SET_GS_FLAGS(check.scene, check.flag);
            GameInteractor_ExecuteOnFlagSet(FLAG_GS_TOKEN, loc->GetActorParams());
            break;
        default:
            break; // gravedigger and none: nothing to set, the check is only marked collected
    }
}

void ApplyExternalCheck(const std::string& name) {
    const auto it = Rando::StaticData::locationNameToEnum.find(name);
    if (it == Rando::StaticData::locationNameToEnum.end() || it->second == RC_UNKNOWN_CHECK) {
        SPDLOG_WARN("Archipelia: location \"{}\" checked on the server is not known to this game", name);
        return;
    }
    const RandomizerCheck rc = it->second;
    Rando::ItemLocation* itemLocation = Rando::Context::GetInstance()->GetItemLocation(rc);
    if (itemLocation->HasObtained()) {
        return;
    }
    Rando::Location* location = Rando::StaticData::GetLocation(rc);
    const bool foreign = ApSave::ForeignInfo(name) != nullptr;

    sApplyingExternal = true;
    if (IsSpecialCheck(rc)) {
        if (!foreign) {
            Impl::GiveRandoItemNow(itemLocation->GetPlacedRandomizerGet());
        }
        itemLocation->SetCheckStatus(RCSHOW_COLLECTED);
    } else {
        if (foreign) {
            itemLocation->SetCheckStatus(RCSHOW_COLLECTED); // before the flags, so the rando handlers give nothing
        }
        SetFlagsFor(location);
        if (location->GetCollectionCheck().type == SPOILER_CHK_NONE ||
            location->GetCollectionCheck().type == SPOILER_CHK_GRAVEDIGGER) {
            itemLocation->SetCheckStatus(RCSHOW_COLLECTED);
        }
    }
    if (rc == RC_MARKET_10_BIG_POES) {
        Flags_SetInfTable(INFTABLE_SPOKE_TO_POE_COLLECTOR_IN_RUINED_MARKET);
        HIGH_SCORE(HS_POE_POINTS) = 1000;
    }
    sApplyingExternal = false;

    CheckTracker::RecalculateAllAreaTotals();
    CheckTracker::RecalculateAvailableChecks();
}

void OnCheckStatus(RandomizerCheck rc, RandomizerCheckStatus status) {
    if (sApplyingExternal || (status != RCSHOW_COLLECTED && status != RCSHOW_SAVED) || rc == RC_UNKNOWN_CHECK ||
        rc >= RC_MAX) {
        return;
    }
    if (rc == RC_WINCON) {
        Impl::ReachGoal();
    }
    ApClient& client = ApClient::GetInstance();
    if (!client.IsSlotConnected()) {
        return; // sent by ResendObtainedChecks on the next connect
    }
    const std::string& name = Rando::StaticData::GetLocation(rc)->GetName();
    if (client.GetLocationId(name) >= 0) {
        client.SendLocationChecks({ name });
    }
}

void ExternalStep() {
    if (sExternal.empty() || !Impl::InGame() || gPlayState->transitionTrigger != TRANS_TRIGGER_OFF) {
        return;
    }
    for (int i = 0; i < kExternalPerFrame && !sExternal.empty(); i++) {
        const std::string name = sExternal.front();
        sExternal.pop_front();
        sExternalQueued.erase(name);
        ApplyExternalCheck(name);
    }
}

} // namespace

namespace Impl {

void RegisterChecks(bool bound) {
    COND_HOOK(OnRandoSetCheckStatus, bound, OnCheckStatus);
    COND_HOOK(OnPlayerUpdate, bound, ExternalStep);
    if (!bound) {
        sExternal.clear();
        sExternalQueued.clear();
    }
}

void ResendObtainedChecks() {
    ApClient& client = ApClient::GetInstance();
    std::vector<std::string> names;
    for (const Rando::Location& location : Rando::StaticData::GetLocationTable()) {
        if (location.GetRandomizerCheck() == RC_UNKNOWN_CHECK || location.GetName().empty()) {
            continue;
        }
        if (!Rando::Context::GetInstance()->GetItemLocation(location.GetRandomizerCheck())->HasObtained()) {
            continue;
        }
        if (client.GetLocationId(location.GetName()) >= 0) {
            names.push_back(location.GetName());
        }
    }
    if (!names.empty()) {
        client.SendLocationChecks(names);
    }
}

void QueueExternalChecks(const std::vector<std::string>& locationNames) {
    for (const std::string& name : locationNames) {
        if (sExternalQueued.insert(name).second) {
            sExternal.push_back(name);
        }
    }
}

bool WinConditionObtained() {
    return Rando::Context::GetInstance()->GetItemLocation(RC_WINCON)->HasObtained();
}

} // namespace Impl

// Our locations that are checked on the server: at connect, on !collect, on other releases.
void OnLocationsChecked(const std::vector<std::string>& locationNames) {
    if (ApSave::IsBound()) {
        Impl::QueueExternalChecks(locationNames);
    }
}

} // namespace ApGameBridge
} // namespace Archipelia
