// Archipelia: foreign item entries of the item table.
//
// The entries copy the shape of RG_ICE_TRAP (custom item, getItemId equal to the RandomizerGet) and draw the mystery
// item model, as the community client (jeromkiller/Shipwright_archipellago (Harkipellago)) does for items of other
// worlds. Randomizer_Item_Give returns early for them (patch marked "Archipelia").

#include "ApItems.h"

#include <cassert>

#include <spdlog/spdlog.h>

#include "ApInterfaces.h"
#include "soh_assets.h"
#include "z64object.h"
#include "soh/Enhancements/custom-message/CustomMessageTypes.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/randomizer/SeedContext.h"
#include "soh/Enhancements/randomizer/draw.h"
#include "soh/Enhancements/randomizer/item.h"
#include "soh/Enhancements/randomizer/static_data.h"
#include "soh/ShipInit.hpp"

namespace Archipelia {
namespace ApItems {

namespace {

struct ForeignItemInfo {
    RandomizerGet rg;
    const char* name;
    GetItemCategory category;
    bool advancement;
};

constexpr ForeignItemInfo kForeignItems[] = {
    { RG_ARCHIPELAGO_ITEM_PROGRESSION, "Archipelago Progression Item", ITEM_CATEGORY_MAJOR, true },
    { RG_ARCHIPELAGO_ITEM_USEFUL, "Archipelago Useful Item", ITEM_CATEGORY_LESSER, false },
    { RG_ARCHIPELAGO_ITEM_JUNK, "Archipelago Junk Item", ITEM_CATEGORY_JUNK, false },
};

} // namespace

RandomizerGet ForeignItemFor(unsigned apFlags) {
    if (apFlags & (AP_FLAG_PROGRESSION | AP_FLAG_TRAP)) {
        return RG_ARCHIPELAGO_ITEM_PROGRESSION;
    }
    if (apFlags & AP_FLAG_USEFUL) {
        return RG_ARCHIPELAGO_ITEM_USEFUL;
    }
    return RG_ARCHIPELAGO_ITEM_JUNK;
}

bool IsForeignItem(RandomizerGet rg) {
    return rg >= RG_ARCHIPELAGO_ITEM_PROGRESSION && rg <= RG_ARCHIPELAGO_ITEM_JUNK;
}

void RegisterForeignItems() {
    using namespace Rando;
    for (const ForeignItemInfo& info : kForeignItems) {
        const Text name = { info.name, info.name, info.name };
        // Same fields as the RG_ICE_TRAP entry: the get item id is the RandomizerGet itself.
        StaticData::RetrieveItem(info.rg) =
            Item(info.rg, name, ITEMTYPE_ITEM, info.rg, info.advancement, LOGIC_NONE, RHT_MYSTERIOUS_ITEM, info.rg,
                 OBJECT_GI_RUPY, GID_RUPEE_GOLD, TEXT_RANDOMIZER_CUSTOM_ITEM, 0x80, CHEST_ANIM_LONG, info.category,
                 MOD_RANDOMIZER, { "an ", "un ", "ein " });
        StaticData::RetrieveItem(info.rg).SetCustomDrawFunc((CustomDrawFunc)Randomizer_DrawMysteryItem);
        StaticData::itemNameToEnum[info.name] = info.rg;
    }
}

bool VerifyForeignItems() {
    using namespace Rando;
    bool ok = true;
    for (const ForeignItemInfo& info : kForeignItems) {
        const Item& item = StaticData::RetrieveItem(info.rg);
        const auto entry = item.GetGIEntry();
        const auto byName = StaticData::itemNameToEnum.find(info.name);
        const bool good = item.GetRandomizerGet() == info.rg && entry != nullptr &&
                          static_cast<int>(entry->getItemId) == static_cast<int>(info.rg) &&
                          entry->modIndex == MOD_RANDOMIZER && entry->drawFunc != nullptr &&
                          byName != StaticData::itemNameToEnum.end() && byName->second == info.rg;
        if (!good) {
            SPDLOG_ERROR("[Archipelia] foreign item entry {} is missing from the item table, was InitItemTable run "
                         "after ShipInit?",
                         info.name);
            ok = false;
        }
    }
    assert(ok);
    return ok;
}

static void RegisterApItemsHooks() {
    RegisterForeignItems();
    COND_HOOK(OnLoadGame, true, []([[maybe_unused]] int32_t fileNum) { VerifyForeignItems(); });
}

static RegisterShipInitFunc sRegisterApItems(RegisterApItemsHooks);

} // namespace ApItems
} // namespace Archipelia
