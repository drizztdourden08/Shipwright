// Archipelia: hint triggers of the Archipelago server mode (port plan, batch B4). Reading a hint in the game
// creates the matching hint on the server:
//   * OnRandoHintRevealed (hint stones, altars, Ganondorf, static hints): foreign hints
//     (slot_data["static_hints"], kept in the save by ApSave) hint the targets in other players' worlds, other
//     hints hint the locations the rando hint names, when the hint clarity is "clear".
//   * OnShopSlotChange: looking at a shop slot hints that slot's location (IdentifyShopItem gives the check).
// Locations that were found already, and junk locations, are not hinted. The text-id-only hints of the community
// client (Anju, scrubs, merchants, fishing, HBA) are not ported here.
//
// Behaviour reference: jeromkiller/Shipwright_archipellago (Harkipellago). No code is copied from it.
#include "ApGameBridge.h"

#include <map>
#include <set>
#include <utility>

#include <spdlog/spdlog.h>

#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/randomizer/SeedContext.h"
#include "soh/Enhancements/randomizer/randomizer.h"
#include "soh/Enhancements/randomizer/static_data.h"
#include "soh/Network/Archipelia/Archipelago/ApClient.h"
#include "soh/Network/Archipelia/Archipelago/ApSave.h"
#include "soh/OTRGlobals.h"

extern "C" {
#include <z64.h>
#include "functions.h"
#include "variables.h"
#include <overlays/actors/ovl_En_GirlA/z_en_girla.h>
extern PlayState* gPlayState;
}

namespace Archipelia {
namespace ApGameBridge {
namespace {

std::map<RandomizerHint, std::vector<ApStaticHintTarget>> sForeignHints; // built from ApSave::StaticHints()
std::set<std::pair<int, int64_t>> sHinted;                               // (player, location id) already sent

void BuildForeignHints() {
    sForeignHints.clear();
    sHinted.clear();
    if (!ApSave::IsBound()) {
        return;
    }
    for (const auto& [name, targets] : ApSave::StaticHints()) {
        const auto it = Rando::StaticData::hintNameToEnum.find(name);
        if (it == Rando::StaticData::hintNameToEnum.end()) {
            SPDLOG_WARN("Archipelia: static hint \"{}\" is not a hint of this game", name);
            continue;
        }
        sForeignHints[static_cast<RandomizerHint>(it->second)] = targets;
    }
}

void SendHint(int player, int64_t locationId) {
    if (sHinted.insert({ player, locationId }).second) {
        ApClient::GetInstance().CreateHints({ locationId }, player);
    }
}

// Hints one of our own locations. Junk is skipped, as is anything found already.
void HintLocal(RandomizerCheck rc) {
    if (rc == RC_UNKNOWN_CHECK || rc >= RC_MAX || Rando::Context::GetInstance()->GetItemLocation(rc)->HasObtained()) {
        return;
    }
    const ApClient& client = ApClient::GetInstance();
    const std::string& name = Rando::StaticData::GetLocation(rc)->GetName();
    const int64_t id = client.GetLocationId(name);
    const auto scout = client.GetSnapshot().scouts.find(name);
    if (id < 0 || scout == client.GetSnapshot().scouts.end() || scout->second.flags == 0) {
        return;
    }
    SendHint(-1, id);
}

void OnHintRevealed(RandomizerHint rh) {
    if (rh == RH_NONE || !ApClient::GetInstance().IsSlotConnected()) {
        return;
    }
    const auto foreign = sForeignHints.find(rh);
    if (foreign != sForeignHints.end()) {
        for (const ApStaticHintTarget& target : foreign->second) {
            if (target.player == ApClient::GetInstance().GetSlot() &&
                target.locationName == Rando::StaticData::GetLocation(RC_LINKS_POCKET)->GetName()) {
                continue; // Link's pocket is not a check
            }
            SendHint(target.player, target.locationId);
        }
        return;
    }
    // Vague hints do not say which location they mean
    if (!Rando::Context::GetInstance()->GetOption(RSK_HINT_CLARITY).Is(RO_HINT_CLARITY_CLEAR)) {
        return;
    }
    Rando::Hint* hint = Rando::Context::GetInstance()->GetHint(rh);
    if (hint == nullptr) {
        return;
    }
    for (const RandomizerCheck rc : hint->GetHintedLocations()) {
        HintLocal(rc);
    }
}

void OnShopSlot(uint8_t cursorIndex, int16_t price) {
    if (gPlayState == nullptr || gPlayState->sceneNum == SCENE_HAPPY_MASK_SHOP ||
        !ApClient::GetInstance().IsSlotConnected()) {
        return; // the happy mask shop is not used in rando
    }
    const ShopItemIdentity shop =
        OTRGlobals::Instance->gRandomizer->IdentifyShopItem(gPlayState->sceneNum, cursorIndex + 1);
    if (shop.enGirlAShopItem == SI_RANDOMIZED_ITEM) {
        HintLocal(shop.identity.randomizerCheck); // vanilla shop items are not checks
    }
}

} // namespace

namespace Impl {

void RegisterHints(bool bound) {
    BuildForeignHints();
    COND_HOOK(OnRandoHintRevealed, bound, OnHintRevealed);
    COND_HOOK(OnShopSlotChange, bound, OnShopSlot);
}

} // namespace Impl

} // namespace ApGameBridge
} // namespace Archipelia
