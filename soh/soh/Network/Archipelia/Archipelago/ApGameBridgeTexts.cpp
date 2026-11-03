// Archipelia: text boxes for foreign items (port plan, batch B4). One OnOpenText filter hook. Filter hooks run
// after all text id hooks (GameInteractor_ExecuteOnOpenText), so the vanilla rando texts are built first and this
// hook replaces them only when the location holds an item of another player (ApSave::ForeignInfo):
//   * the get-item box of a foreign item: "You found X for Player!" (nothing is given, the RG is a no-op),
//   * merchants, shop slots and scrubs that sell a foreign item,
//   * the cursed skulltula people that name their reward.
// The location of the get-item box comes from Randomizer_GetQueuedCheck(): Message_StartTextbox opens the box before
// Randomizer_Item_Give clears the rando check queue.
//
// Behaviour reference: jeromkiller/Shipwright_archipellago (Harkipellago). No code is copied from it.
#include "ApGameBridge.h"

#include <spdlog/spdlog.h>

#include "soh/Enhancements/custom-message/CustomMessageManager.h"
#include "soh/Enhancements/custom-message/CustomMessageTypes.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/randomizer/SeedContext.h"
#include "soh/Enhancements/randomizer/randomizer.h"
#include "soh/Enhancements/randomizer/static_data.h"
#include "soh/Network/Archipelia/Archipelago/ApSave.h"
#include "soh/ObjectExtension/ObjectExtension.h"
#include "soh/OTRGlobals.h"

extern "C" {
#include <z64.h>
#include "macros.h"
#include "functions.h"
#include "variables.h"
#include "z64item.h"
#include <overlays/actors/ovl_En_Dns/z_en_dns.h>
extern PlayState* gPlayState;
}

namespace Archipelia {
namespace ApGameBridge {
namespace {

HOOK_ID sFilterId = 0;

const ApForeignInfo* ForeignAt(RandomizerCheck rc) {
    if (rc == RC_UNKNOWN_CHECK || rc >= RC_MAX) {
        return nullptr;
    }
    return ApSave::ForeignInfo(Rando::StaticData::GetLocation(rc)->GetName());
}

// "Item (Player)" with the colour of the item class, for sentences and shop lists.
std::string ForeignName(const ApForeignInfo& info) {
    return std::string(Impl::ColorFor(info.flags)) + Impl::SanitizeName(info.itemName) + "%w (%r" +
           Impl::SanitizeName(info.playerName) + "%w)";
}

void LoadMessage(CustomMessage& msg, bool* loadFromMessageTable) {
    msg.AutoFormat();
    msg.LoadIntoFont();
    *loadFromMessageTable = false;
}

void BuildGetItemText(bool* loadFromMessageTable) {
    const ApForeignInfo* info = ForeignAt(Randomizer_GetQueuedCheck());
    if (info == nullptr) {
        return;
    }
    CustomMessage msg("You found [[color]][[item]]%w for %r[[player]]%w!",
                      "Du hast [[color]][[item]]%w für %r[[player]]%w gefunden!",
                      "Vous avez trouvé [[color]][[item]]%w pour %r[[player]]%w!", TEXTBOX_TYPE_BLUE);
    msg.Replace("[[color]]", Impl::ColorFor(info->flags));
    msg.Replace("[[item]]", Impl::SanitizeName(info->itemName));
    msg.Replace("[[player]]", Impl::SanitizeName(info->playerName));

    Player* player = GET_PLAYER(gPlayState);
    const int16_t rgid = player->getItemEntry.objectId != OBJECT_INVALID ? player->getItemEntry.getItemId
                                                                           : player->getItemId;
    if (Rando::StaticData::RetrieveItem(static_cast<RandomizerGet>(rgid)).HasCustomIcon()) {
        msg.AutoFormat(ITEM_CUSTOM);
    } else {
        msg.AutoFormat();
    }
    msg.LoadIntoFont();
    *loadFromMessageTable = false;
}

// Merchants that sell one fixed check with the same question.
void BuildOfferText(RandomizerCheck rc, bool* loadFromMessageTable) {
    const ApForeignInfo* info = ForeignAt(rc);
    if (info == nullptr) {
        return;
    }
    CustomMessage msg("Want to buy [[1]] for %y[[2]] Rupees%w?\x1B%gYes&No%w",
                      "Möchten Sie [[1]] für %y[[2]] Rubin%w kaufen?\x1B%gJa&Nein%w",
                      "Voulez-vous acheter [[1]] pour %y[[2]] Rubis%w?\x1B%gOui&Non%w");
    msg.Replace("[[1]]", ForeignName(*info));
    msg.Replace("[[2]]", std::to_string(Rando::Context::GetInstance()->GetItemLocation(rc)->GetPrice()));
    LoadMessage(msg, loadFromMessageTable);
}

void BuildScrubText(bool* loadFromMessageTable) {
    Actor* talkActor = GET_PLAYER(gPlayState)->talkActor;
    if (talkActor == nullptr) {
        return;
    }
    ScrubIdentity* scrub = ObjectExtension::GetInstance().Get<ScrubIdentity>(reinterpret_cast<EnDns*>(talkActor));
    if (scrub == nullptr) {
        return;
    }
    const RandomizerCheck rc = scrub->identity.randomizerCheck;
    const ApForeignInfo* info = ForeignAt(rc);
    if (info == nullptr) {
        return;
    }
    const uint16_t price = Rando::Context::GetInstance()->GetItemLocation(rc)->GetPrice();
    // \x12\x38\x82 and \x07\x10\xA3 are the box setup and the jump of the vanilla scrub text
    CustomMessage msg;
    if (price == 0) {
        msg = CustomMessage("\x12\x38\x82"
                            "All right! You win! In return for sparing me, I will give you [[1]]!&"
                            "Please, take it!\x07\x10\xA3",
                            "\x12\x38\x82"
                            "In Ordnung! Du gewinnst! Im Austausch dafür, dass Du mich verschont hast, "
                            "werde ich Dir [[1]] geben!\x07\x10\xA3",
                            "\x12\x38\x82"
                            "J'me rends! Laisse-moi partir et en échange, je te donne [[1]]! "
                            "Vas-y prends le!\x07\x10\xA3");
    } else {
        msg = CustomMessage("\x12\x38\x82"
                            "All right! You win! In return for sparing me, I will sell you [[1]]! "
                            "%y[[2]] Rupees%w it is!\x07\x10\xA3",
                            "\x12\x38\x82"
                            "Ich gebe auf! Ich verkaufe Dir [[1]] für %y[[2]] Rubine%w!\x07\x10\xA3",
                            "\x12\x38\x82"
                            "J'abandonne! Tu veux bien m'acheter [[1]]? "
                            "Ça fera %y[[2]] Rubis%w!\x07\x10\xA3");
    }
    msg.Replace("[[1]]", ForeignName(*info));
    msg.Replace("[[2]]", std::to_string(price));
    LoadMessage(msg, loadFromMessageTable);
}

// Shop slot texts: the text id counts the shop items (textId - TEXT_SHOP_ITEM_RANDOM[_CONFIRM]).
void BuildShopText(uint16_t textId, bool* loadFromMessageTable) {
    const bool confirm = textId >= TEXT_SHOP_ITEM_RANDOM_CONFIRM;
    const int slot = textId - (confirm ? TEXT_SHOP_ITEM_RANDOM_CONFIRM : TEXT_SHOP_ITEM_RANDOM);
    const RandomizerCheck rc = OTRGlobals::Instance->gRandomizer->GetCheckFromRandomizerInf(
        static_cast<RandomizerInf>(slot + RAND_INF_SHOP_ITEMS_KF_SHOP_ITEM_1));
    const ApForeignInfo* info = ForeignAt(rc);
    if (info == nullptr) {
        return;
    }
    CustomMessage msg =
        confirm ? CustomMessage("\x08[[1]]  %y[[2]]_Rupees%w\x09\x1B%gBuy&Don't buy%w\x09\x02",
                                "\x08[[1]]  %y[[2]]_Rubine%w\x09\x1B%gKaufen&Nicht kaufen%w\x09\x02",
                                "\x08[[1]]  %y[[2]]_Rubis%w\x09\x1B%gAcheter&Ne pas acheter%w\x09\x02")
                : CustomMessage("\x08[[1]]  %y[[2]]_Rupees%w&Special deal! %rONE LEFT%w!\x0A\x02",
                                "\x08[[1]]  %y[[2]]_Rubine%w&Sonderangebot! %rNUR NOCH EINES VERFÜGBAR%w!\x0A\x02",
                                "\x08[[1]]  %y[[2]]_Rubis%w&Offre spéciale! %rDERNIER EN STOCK%w!\x0A\x02");
    msg.Replace("[[1]]", ForeignName(*info));
    msg.Replace("[[2]]", std::to_string(Rando::Context::GetInstance()->GetItemLocation(rc)->GetPrice()));
    LoadMessage(msg, loadFromMessageTable);
}

void BuildSkulltulaText(RandomizerCheck rc, int count, bool* loadFromMessageTable) {
    const ApForeignInfo* info = ForeignAt(rc);
    if (info == nullptr) {
        return;
    }
    CustomMessage msg("Yeaaarrgh! I'm cursed!!^Please save me by destroying %y[[d]] Spiders of the Curse%w and I will "
                      "give you [[1]]!",
                      "Yeaaarrgh! Ich bin verflucht!^Bitte rette mich, indem Du %y[[d]] Skulltulas%w zerstörst und "
                      "ich werde Dir dafür [[1]] geben!",
                      "Yeaaarrgh! Je suis maudit!^Détruit encore %y[[d]] Araignées de la Malédiction%w et j'aurai "
                      "quelque chose à te donner! ([[1]])");
    msg.Replace("[[d]]", std::to_string(count));
    msg.Replace("[[1]]", ForeignName(*info));
    LoadMessage(msg, loadFromMessageTable);
}

// Same conditions as the vanilla rando texts, so a box they left alone stays alone.
void BuildSkulltulaPeople(uint16_t textId, bool* loadFromMessageTable) {
    auto ctx = Rando::Context::GetInstance();
    if (textId == TEXT_SKULLTULA_PEOPLE_MAKE_YOU_VERY_RICH) {
        if (ctx->GetOption(RSK_KAK_100_SKULLS_HINT).Get()) {
            BuildSkulltulaText(RC_KAK_100_GOLD_SKULLTULA_REWARD, 100, loadFromMessageTable);
        }
        return;
    }
    const int16_t params = GET_PLAYER(gPlayState)->talkActor != nullptr ? GET_PLAYER(gPlayState)->talkActor->params : 0;
    if (params == 1 && ctx->GetOption(RSK_KAK_10_SKULLS_HINT).Get()) {
        BuildSkulltulaText(RC_KAK_10_GOLD_SKULLTULA_REWARD, 10, loadFromMessageTable);
    } else if (params == 2 && ctx->GetOption(RSK_KAK_20_SKULLS_HINT).Get()) {
        BuildSkulltulaText(RC_KAK_20_GOLD_SKULLTULA_REWARD, 20, loadFromMessageTable);
    } else if (params == 3 && ctx->GetOption(RSK_KAK_30_SKULLS_HINT).Get()) {
        BuildSkulltulaText(RC_KAK_30_GOLD_SKULLTULA_REWARD, 30, loadFromMessageTable);
    } else if (params == 4 && ctx->GetOption(RSK_KAK_40_SKULLS_HINT).Get()) {
        BuildSkulltulaText(RC_KAK_40_GOLD_SKULLTULA_REWARD, 40, loadFromMessageTable);
    } else if (params == 5 && ctx->GetOption(RSK_KAK_50_SKULLS_HINT).Get()) {
        BuildSkulltulaText(RC_KAK_50_GOLD_SKULLTULA_REWARD, 50, loadFromMessageTable);
    }
}

bool TextMatches(uint16_t* textId, bool* loadFromMessageTable) {
    const uint16_t id = *textId;
    return id == TEXT_RANDOMIZER_CUSTOM_ITEM || id == TEXT_BEAN_SALESMAN_BUY_FOR_10 || id == TEXT_MEDIGORON ||
           id == TEXT_GRANNYS_SHOP || id == TEXT_CARPET_SALESMAN_1 || id == TEXT_SCRUB_RANDOM ||
           (id >= TEXT_SHOP_ITEM_RANDOM && id <= TEXT_SHOP_ITEM_RANDOM_CONFIRM_END) ||
           id == TEXT_SKULLTULA_PEOPLE_IM_CURSED || id == TEXT_SKULLTULA_PEOPLE_MAKE_YOU_VERY_RICH;
}

void BuildText(uint16_t* textId, bool* loadFromMessageTable) {
    const uint16_t id = *textId;
    if (gPlayState == nullptr) {
        return;
    }
    if (id == TEXT_RANDOMIZER_CUSTOM_ITEM) {
        BuildGetItemText(loadFromMessageTable);
    } else if (id == TEXT_BEAN_SALESMAN_BUY_FOR_10) {
        BuildOfferText(RC_ZR_MAGIC_BEAN_SALESMAN, loadFromMessageTable);
    } else if (id == TEXT_MEDIGORON) {
        BuildOfferText(RC_GC_MEDIGORON, loadFromMessageTable);
    } else if (id == TEXT_GRANNYS_SHOP) {
        if (!Flags_GetRandomizerInf(RAND_INF_MERCHANTS_GRANNYS_SHOP) &&
            (Rando::Context::GetInstance()->GetOption(RSK_SHUFFLE_ADULT_TRADE).Get() ||
             INV_CONTENT(ITEM_CLAIM_CHECK) == ITEM_CLAIM_CHECK)) {
            BuildOfferText(RC_KAK_GRANNYS_SHOP, loadFromMessageTable);
        }
    } else if (id == TEXT_CARPET_SALESMAN_1) {
        if (!Flags_GetRandomizerInf(RAND_INF_MERCHANTS_CARPET_SALESMAN)) {
            BuildOfferText(RC_WASTELAND_BOMBCHU_SALESMAN, loadFromMessageTable);
        }
    } else if (id == TEXT_SCRUB_RANDOM) {
        BuildScrubText(loadFromMessageTable);
    } else if (id >= TEXT_SHOP_ITEM_RANDOM && id <= TEXT_SHOP_ITEM_RANDOM_CONFIRM_END) {
        BuildShopText(id, loadFromMessageTable);
    } else {
        BuildSkulltulaPeople(id, loadFromMessageTable);
    }
}

} // namespace

namespace Impl {

void RegisterTexts(bool bound) {
    GameInteractor::Instance->UnregisterGameHookForFilter<GameInteractor::OnOpenText>(sFilterId);
    sFilterId = 0;
    if (bound) {
        sFilterId = GameInteractor::Instance->RegisterGameHookForFilter<GameInteractor::OnOpenText>(TextMatches,
                                                                                                     BuildText);
    }
}

} // namespace Impl

} // namespace ApGameBridge
} // namespace Archipelia
