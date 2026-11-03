// Archipelia: item receive queue of the Archipelago server mode (port plan, batch B4).
//
// Flow of an item (see also the report of the batch):
//   ReceivedItems -> ApClient -> OnItemsReceived: keeps items from ApSave::LastReceivedIndex() on, in index order, in
//   sQueue -> OnPlayerUpdate gives the front item -> the index moves (SetLastReceivedIndex) only after the give is
//   confirmed, so a lost item is given again instead of skipped.
//
// Two ways to give:
//   * instant: Item_Give / Randomizer_Item_Give at once and the index moves at once (the proven Anchor way,
//     soh/Network/Anchor/Packets/GiveItem.cpp). This is the default (CVAR_AP_INSTANT_RECEIVE) and is also used for
//     items the server itself sends (start inventory, !getitem).
//   * GI mode: GiveItemEntryWithoutActor, i.e. the get-item animation. Only started when the player is free, no
//     get-item is pending (player->getItemId == GI_NONE) and the rando check queue holds nothing
//     (Randomizer_GetQueuedCheck()). The index moves when OnItemReceive reports the same entry. If the entry vanishes
//     (another give overwrote it) the item is offered again after a short idle time.
// Ice traps are queued on gSaveContext.ship.pendingIceTrapCount in both modes, like Anchor does.
//
// Behaviour reference: jeromkiller/Shipwright_archipellago (Harkipellago). No code is copied from it.
#include "ApGameBridge.h"

#include <algorithm>
#include <deque>

#include <libultraship/bridge/consolevariablebridge.h>
#include <spdlog/spdlog.h>

#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/randomizer/randomizer.h"
#include "soh/Enhancements/randomizer/static_data.h"
#include "soh/Network/Archipelia/Archipelago/ApClient.h"
#include "soh/Network/Archipelia/Archipelago/ApSave.h"
#include "soh/Network/Archipelia/Options/ApCVars.h"
#include "soh/OTRGlobals.h"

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

constexpr int kInstantPerFrame = 8; // start inventories can hold hundreds of items
constexpr int kLostAfterFrames = 40; // GI mode: idle frames before an unconfirmed item is offered again

std::deque<ApReceivedItem> sQueue;
int sNextIndex = 0; // server index of the next item that may enter sQueue
bool sGapSyncAsked = false;

bool sInFlight = false; // the front item was handed to the player and waits for OnItemReceive
int sFlightModIndex = 0;
int sFlightItemId = 0;
int sFlightGetItemId = 0;
int sIdleFrames = 0;

RandomizerGet ResolveItem(const std::string& name) {
    const auto it = Rando::StaticData::itemNameToEnum.find(name);
    if (it == Rando::StaticData::itemNameToEnum.end() || it->second == RG_NONE) {
        return RG_NONE;
    }
    RandomizerGet rg = it->second;
    if (rg != RG_ICE_TRAP &&
        OTRGlobals::Instance->gRandomizer->GetItemObtainabilityFromRandomizerGet(rg) != CAN_OBTAIN) {
        rg = RG_BLUE_RUPEE; // an item this save cannot take (as the community client does)
    }
    return rg;
}

// The item is in the player's hands: move the index and drop it from the queue.
void Confirm() {
    if (sQueue.empty()) {
        return;
    }
    ApSave::SetLastReceivedIndex(sQueue.front().index + 1);
    sQueue.pop_front();
    sInFlight = false;
    sIdleFrames = 0;
}

void Announce(const ApReceivedItem& item, const GetItemEntry& entry) {
    if (entry.getItemCategory == ITEM_CATEGORY_JUNK) {
        return;
    }
    const ApClient& client = ApClient::GetInstance();
    const bool own = item.player == client.GetSlot();
    Impl::Notify(own ? std::string("You") : Impl::SanitizeName(item.playerName), own ? " found " : " sent ",
                 Impl::SanitizeName(item.itemName));
}

// Same steps as Anchor's HandlePacket_GiveItem for an item that is not an ice trap.
void GiveInstant(const GetItemEntry& entry) {
    if (entry.modIndex == MOD_NONE) {
        if (entry.getItemId == GI_SWORD_BGS) {
            gSaveContext.bgsFlag = true;
        }
        Item_Give(gPlayState, static_cast<u8>(entry.itemId));
    } else if (entry.modIndex == MOD_RANDOMIZER) {
        Randomizer_Item_Give(gPlayState, entry);
    }

    // Full heal if getting a heart container or piece
    if (entry.gid == GID_HEART_CONTAINER || entry.gid == GID_HEART_PIECE) {
        gSaveContext.healthAccumulator = 0x140;
    }

    // Handle if the player gets a 4th heart piece (usually handled in z_message)
    s32 heartPieces = (s32)(gSaveContext.inventory.questItems & 0xF0000000) >> (QUEST_HEART_PIECE + 4);
    if (heartPieces >= 4) {
        gSaveContext.inventory.questItems &= ~0xF0000000;
        gSaveContext.inventory.questItems += (heartPieces % 4) << (QUEST_HEART_PIECE + 4);
        gSaveContext.healthCapacity += 0x10 * (heartPieces / 4);
        gSaveContext.health += 0x10 * (heartPieces / 4);
    }
}

bool PlayerIsFree(Player* player) {
    return !GameInteractor::IsGameplayPaused() && !(player->stateFlags1 & PLAYER_STATE1_IN_ITEM_CS) &&
           !(player->stateFlags1 & PLAYER_STATE1_GETTING_ITEM) && !(player->stateFlags1 & PLAYER_STATE1_CARRYING_ACTOR);
}

// Gives the front item. Returns false when it has to wait (GI mode busy, or handed over and waiting for confirmation).
bool ProcessFront(Player* player) {
    const ApReceivedItem& item = sQueue.front();
    const RandomizerGet rg = ResolveItem(item.itemName);
    if (rg == RG_NONE) {
        SPDLOG_WARN("Archipelia: unknown item \"{}\" (index {}), skipped", item.itemName, item.index);
        Confirm();
        return true;
    }
    const GetItemEntry entry = Rando::StaticData::RetrieveItem(rg).GetGIEntry_Copy();

    if (rg == RG_ICE_TRAP) {
        gSaveContext.ship.pendingIceTrapCount++;
        Impl::Notify(Impl::SanitizeName(item.playerName), " sent a trap", "");
        Confirm();
        return true;
    }

    // The server's own items (start inventory, !getitem) never get an animation.
    const bool instant = CVarGetInteger(CVAR_AP_INSTANT_RECEIVE, 1) != 0 || item.player == 0;
    if (instant) {
        if (gPlayState->gameOverCtx.state != GAMEOVER_INACTIVE || gPlayState->transitionTrigger != TRANS_TRIGGER_OFF) {
            return false;
        }
        GiveInstant(entry);
        Announce(item, entry);
        Confirm();
        return true;
    }

    if (!PlayerIsFree(player) || player->getItemId != GI_NONE || Randomizer_GetQueuedCheck() != RC_UNKNOWN_CHECK) {
        return false;
    }
    if (GiveItemEntryWithoutActor(gPlayState, entry)) {
        sInFlight = true;
        sIdleFrames = 0;
        sFlightModIndex = entry.modIndex;
        sFlightItemId = entry.itemId;
        sFlightGetItemId = entry.getItemId;
    }
    return false;
}

void GiveStep() {
    if (sQueue.empty() || !Impl::InGame()) {
        return;
    }
    Player* player = GET_PLAYER(gPlayState);
    if (player == nullptr) {
        return;
    }
    if (sInFlight) {
        // Nothing is pending on the player any more and no confirmation came: another give took the slot.
        const bool idle = player->getItemId == GI_NONE && !(player->stateFlags1 & PLAYER_STATE1_GETTING_ITEM);
        sIdleFrames = idle ? sIdleFrames + 1 : 0;
        if (sIdleFrames > kLostAfterFrames) {
            SPDLOG_WARN("Archipelia: item {} was not confirmed, offering it again", sQueue.front().index);
            sInFlight = false;
            sIdleFrames = 0;
        }
        return;
    }
    for (int i = 0; i < kInstantPerFrame && !sQueue.empty() && !sInFlight; i++) {
        if (!ProcessFront(player)) {
            break;
        }
    }
}

// OnItemReceive fires from Return_Item_Entry for every item the player gets. Only the entry in flight counts.
void ConfirmStep(GetItemEntry received) {
    if (!sInFlight || sQueue.empty()) {
        return;
    }
    if (received.modIndex == sFlightModIndex && received.itemId == sFlightItemId &&
        received.getItemId == sFlightGetItemId) {
        Confirm();
    }
}

} // namespace

namespace Impl {

void RegisterItems(bool bound) {
    COND_HOOK(OnPlayerUpdate, bound, GiveStep);
    COND_HOOK(OnItemReceive, bound, ConfirmStep);
}

void GiveRandoItemNow(RandomizerGet item) {
    if (item != RG_NONE && gPlayState != nullptr) {
        GiveInstant(Rando::StaticData::RetrieveItem(item).GetGIEntry_Copy());
    }
}

void ResyncItems(bool askServer) {
    sQueue.clear();
    sInFlight = false;
    sIdleFrames = 0;
    sGapSyncAsked = false;
    sNextIndex = ApSave::LastReceivedIndex();
    if (askServer) {
        ApClient::GetInstance().Sync();
    }
}

} // namespace Impl

// Items from the server, in index order. Called for every ReceivedItems packet, also for the full resend on reconnect
// and after a Sync, so everything below the save's index (or already queued) is ignored.
void OnItemsReceived(const std::vector<ApReceivedItem>& items) {
    if (!ApSave::IsBound()) {
        return; // a file that is not bound, or none loaded: the resync on load asks again
    }
    sNextIndex = std::max(sNextIndex, ApSave::LastReceivedIndex());
    for (const ApReceivedItem& item : items) {
        if (item.index < sNextIndex) {
            continue;
        }
        if (item.index > sNextIndex) {
            // A hole in the list: ask for everything again, once
            if (!sGapSyncAsked) {
                sGapSyncAsked = true;
                ApClient::GetInstance().Sync();
            }
            return;
        }
        sQueue.push_back(item);
        sNextIndex++;
    }
}

} // namespace ApGameBridge
} // namespace Archipelia
