// Archipelia: scouted items, prices, win condition locations and ice trap disguises.
//
// Derived from ParseArchipelagoItemsLocations of the community client jeromkiller/Shipwright_archipellago
// (Harkipellago). Own items keep their SoH RandomizerGet, items of other worlds become one of the three
// RG_ARCHIPELAGO_ITEM_* by their AP flags (ApItems). A location is "shuffled" in 9.3.1 when its placed item is not
// RG_NONE, so locations without a scout stay RG_NONE and behave as vanilla.

#include "ApSeedBuilder.h"

#include <spdlog/spdlog.h>

#include "ApItems.h"
#include "ApNames.h"
#include "soh/Enhancements/randomizer/SeedContext.h"
#include "soh/Enhancements/randomizer/static_data.h"

namespace Archipelia {
namespace ApSeedBuilder {
namespace Detail {

namespace {

using nlohmann::json;

// Items an own ice trap can pretend to be (community list, all exist in the 9.3.1 item table).
void FillIceTrapModels() {
    const auto ctx = Rando::Context::GetInstance();
    ctx->possibleIceTrapModels = {
        RG_MIRROR_SHIELD,    RG_BOOMERANG,         RG_LENS_OF_TRUTH,        RG_MEGATON_HAMMER,
        RG_IRON_BOOTS,       RG_HOVER_BOOTS,       RG_STONE_OF_AGONY,       RG_DINS_FIRE,
        RG_FARORES_WIND,     RG_NAYRUS_LOVE,       RG_FIRE_ARROWS,          RG_ICE_ARROWS,
        RG_LIGHT_ARROWS,     RG_DOUBLE_DEFENSE,    RG_CLAIM_CHECK,          RG_PROGRESSIVE_HOOKSHOT,
        RG_PROGRESSIVE_STRENGTH, RG_PROGRESSIVE_BOMB_BAG, RG_PROGRESSIVE_BOW, RG_PROGRESSIVE_SLINGSHOT,
        RG_PROGRESSIVE_WALLET,   RG_PROGRESSIVE_SCALE,    RG_PROGRESSIVE_MAGIC_METER,
    };
}

RandomizerCheck FindLocation(const std::string& apName) {
    const auto& map = Rando::StaticData::locationNameToEnum;
    const auto it = map.find(ApNames::LocationNameCompat(apName));
    return it == map.end() ? RC_UNKNOWN_CHECK : it->second;
}

RandomizerGet FindItem(const std::string& apName) {
    const auto& map = Rando::StaticData::itemNameToEnum;
    const auto it = map.find(ApNames::ItemNameCompat(apName));
    return it == map.end() ? RG_NONE : it->second;
}

void ResetPlacedItems() {
    const auto ctx = Rando::Context::GetInstance();
    for (int rc = 1; rc < RC_MAX; rc++) {
        const auto location = ctx->GetItemLocation(rc);
        location->SetPlacedItem(RG_NONE);
        // Unshuffled tokens are plain tokens, as in a normal seed.
        if (Rando::StaticData::GetLocation(static_cast<RandomizerCheck>(rc))->GetRCType() == RCTYPE_SKULL_TOKEN) {
            location->SetPlacedItem(RG_GOLD_SKULLTULA_TOKEN);
        }
    }
}

// Returns false when nothing was placed.
bool PlaceScouts(const ApSnapshot& snapshot) {
    const auto ctx = Rando::Context::GetInstance();
    size_t placed = 0;
    size_t unknownLocations = 0;
    size_t unknownItems = 0;
    for (const auto& [locationName, scout] : snapshot.scouts) {
        const RandomizerCheck rc = FindLocation(locationName);
        if (rc == RC_UNKNOWN_CHECK) {
            SPDLOG_ERROR("[Archipelia] unknown location '{}', skipped", locationName);
            unknownLocations++;
            continue;
        }
        RandomizerGet item = RG_NONE;
        if (scout.player == snapshot.slot) {
            item = FindItem(scout.itemName);
            if (item == RG_NONE) {
                // A real item the build does not know: keep the location playable, tell the maintainer.
                SPDLOG_ERROR("[Archipelia] unknown own item '{}' at '{}', placed a blue rupee (add it to ApNames)",
                             scout.itemName, locationName);
                item = RG_BLUE_RUPEE;
                unknownItems++;
            }
        } else {
            item = ApItems::ForeignItemFor(scout.flags);
        }
        ctx->AddLocation(rc);
        const auto location = ctx->GetItemLocation(rc);
        location->SetPlacedItem(item);
        location->SetAsHintable();
        placed++;
    }
    SPDLOG_INFO("[Archipelia] placed {} scouted locations ({} unknown locations, {} unknown own items)", placed,
                unknownLocations, unknownItems);
    return placed > 0;
}

// slot_data shop_vanilla_items (location -> item) and shop_prices (location -> price).
void PlaceShops(const json& slotData) {
    const auto ctx = Rando::Context::GetInstance();
    if (const auto items = slotData.find("shop_vanilla_items"); items != slotData.end() && items->is_object()) {
        for (const auto& [locationName, itemName] : items->items()) {
            const RandomizerCheck rc = FindLocation(locationName);
            const RandomizerGet item = itemName.is_string() ? FindItem(itemName.get<std::string>()) : RG_NONE;
            if (rc == RC_UNKNOWN_CHECK || item == RG_NONE) {
                SPDLOG_ERROR("[Archipelia] shop_vanilla_items entry '{}' is unknown", locationName);
                continue;
            }
            // A scout (shuffled shops) wins over the vanilla item.
            if (ctx->GetItemLocation(rc)->GetPlacedRandomizerGet() == RG_NONE) {
                ctx->GetItemLocation(rc)->SetPlacedItem(item);
            }
        }
    }
    if (const auto prices = slotData.find("shop_prices"); prices != slotData.end() && prices->is_object()) {
        for (const auto& [locationName, price] : prices->items()) {
            const RandomizerCheck rc = FindLocation(locationName);
            if (rc == RC_UNKNOWN_CHECK || !price.is_number()) {
                SPDLOG_ERROR("[Archipelia] shop_prices entry '{}' is unknown", locationName);
                continue;
            }
            ctx->GetItemLocation(rc)->SetCustomPrice(price.get<uint16_t>());
        }
    }
}

// The locations 9.3.1 adds at the root for the boss key trigger, the win condition and Ganon.
void PlaceTriggerLocations() {
    const auto ctx = Rando::Context::GetInstance();
    if (ctx->GBKCondition() != RO_CHECK_TRIGGER_NONE) {
        ctx->AddLocation(RC_GANONS_BOSS_KEY);
        ctx->GetItemLocation(RC_GANONS_BOSS_KEY)->SetPlacedItem(RG_GANONS_CASTLE_BOSS_KEY);
    }
    if (ctx->WinCondition() == RO_WINCON_DEFEAT_GANON) {
        ctx->GetItemLocation(RC_GANON)->SetPlacedItem(RG_TRIFORCE); // the win condition
    } else {
        ctx->GetItemLocation(RC_GANON)->SetPlacedItem(RG_BLUE_RUPEE);
        ctx->GetItemLocation(RC_GANON)->SetHidden(true);
        ctx->AddLocation(RC_WINCON);
        ctx->GetItemLocation(RC_WINCON)->SetPlacedItem(RG_TRIFORCE);
    }
}

} // namespace

bool PlaceItems(const ApSnapshot& snapshot, std::string* error) {
    const auto ctx = Rando::Context::GetInstance();
    ResetPlacedItems();
    if (!PlaceScouts(snapshot)) {
        if (error != nullptr) {
            *error = "the snapshot holds no scouted location this build knows";
        }
        return false;
    }
    PlaceShops(snapshot.slotData);
    PlaceTriggerLocations();

    // Disguises of own ice traps, drawn from the seeded rng like a normal seed.
    FillIceTrapModels();
    ctx->CreateItemOverrides();
    return true;
}

} // namespace Detail
} // namespace ApSeedBuilder
} // namespace Archipelia
