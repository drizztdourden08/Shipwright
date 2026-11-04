// Archipelia: slot_data to 9.3.1 option mapping, name compatibility and text sanitizing.
//
// The option list and SanitizeName's character set derive from the community client
// jeromkiller/Shipwright_archipellago (Harkipellago), ParseArchipelagoOptions and SanitizeName, checked against the
// 9.3.1 enums and against worlds/oot_soh/Options.py (HarbourMasters/Archipelago-SoH, commit 7bd37c77).

#include "ApNames.h"

#include <map>
#include <set>

#include "soh/Enhancements/randomizer/randomizerEnums.h"

namespace Archipelia {
namespace ApNames {

namespace {

// Helper to keep the table one line per option.
#define ARRAY_SIZE_OF(a) (sizeof(a) / sizeof((a)[0]))
#define DIRECT(slot, key) { slot, key, ApValueKind::Direct, 0, nullptr, 0 }
#define OFFSET(slot, key, off) { slot, key, ApValueKind::Offset, off, nullptr, 0 }
#define TABLE(slot, key, tbl) { slot, key, ApValueKind::Table, 0, tbl, ARRAY_SIZE_OF(tbl) }

// The apworld numbers rainbow bridge greg as 7. In 9.3.1 7 is triforce pieces and greg is 8.
const uint8_t kBridgeTable[] = { RO_BRIDGE_VANILLA, RO_BRIDGE_ALWAYS_OPEN, RO_BRIDGE_STONES,   RO_BRIDGE_MEDALLIONS,
                                 RO_BRIDGE_DUNGEON_REWARDS, RO_BRIDGE_DUNGEONS, RO_BRIDGE_TOKENS, RO_BRIDGE_GREG };
// 9.3.1 has an extra "own dungeon" value between end of dungeons and any dungeon.
const uint8_t kDungeonRewardTable[] = { RO_DUNGEON_REWARDS_VANILLA, RO_DUNGEON_REWARDS_END_OF_DUNGEON,
                                        RO_DUNGEON_REWARDS_ANY_DUNGEON, RO_DUNGEON_REWARDS_OVERWORLD,
                                        RO_DUNGEON_REWARDS_ANYWHERE };
// 9.3.1 has an extra "hyrule loach" value at index 1.
const uint8_t kFishTable[] = { RO_FISHSANITY_OFF, RO_FISHSANITY_POND, RO_FISHSANITY_OVERWORLD, RO_FISHSANITY_BOTH };
// 9.3.1 has no "on plus ganon's" value, ganon's soul is its own option.
const uint8_t kBossSoulTable[] = { RO_BOSS_SOULS_OFF, RO_BOSS_SOULS_ON, RO_BOSS_SOULS_ON };
// 9.3.1 has an extra "random" value at index 1.
const uint8_t kKeyRingsTable[] = { RO_KEYRINGS_OFF, RO_KEYRINGS_COUNT, RO_KEYRINGS_SELECTION };
const uint8_t kKeyRingForDungeonTable[] = { RO_KEYRING_FOR_DUNGEON_OFF, RO_KEYRING_FOR_DUNGEON_ON };
// The apworld toggle only knows vanilla and shuffled. Skip Waking Talon is set with skip_child_zelda.
const uint8_t kWeirdEggTable[] = { RO_WEIRD_EGG_VANILLA, RO_WEIRD_EGG_SHUFFLED };

// clang-format off
const std::vector<ApOptionRule> kRules = {
    // World state
    DIRECT("closed_forest",                                RSK_FOREST),
    DIRECT("door_of_time",                                 RSK_DOOR_OF_TIME),
    DIRECT("zoras_fountain",                               RSK_ZORAS_FOUNTAIN),
    DIRECT("sleeping_waterfall",                           RSK_SLEEPING_WATERFALL),
    DIRECT("jabu_jabu",                                    RSK_JABU_OPEN),
    DIRECT("lock_overworld_doors",                         RSK_LOCK_OVERWORLD_DOORS),
    DIRECT("fortress_carpenters",                          RSK_GERUDO_FORTRESS),
    DIRECT("medallion_locked_trials",                      RSK_MEDALLION_LOCKED_TRIALS),
    DIRECT("no_logic",                                     RSK_NO_LOGIC),
    // Rainbow bridge
    TABLE ("rainbow_bridge",                               RSK_RAINBOW_BRIDGE, kBridgeTable),
    DIRECT("rainbow_bridge_greg_modifier",                 RSK_BRIDGE_OPTIONS),
    DIRECT("rainbow_bridge_stones_required",               RSK_RAINBOW_BRIDGE_STONE_COUNT),
    DIRECT("rainbow_bridge_medallions_required",           RSK_RAINBOW_BRIDGE_MEDALLION_COUNT),
    DIRECT("rainbow_bridge_dungeon_rewards_required",      RSK_RAINBOW_BRIDGE_REWARD_COUNT),
    DIRECT("rainbow_bridge_dungeons_required",             RSK_RAINBOW_BRIDGE_DUNGEON_COUNT),
    DIRECT("rainbow_bridge_skull_tokens_required",         RSK_RAINBOW_BRIDGE_TOKEN_COUNT),
    // Shuffles
    DIRECT("shuffle_songs",                                RSK_SHUFFLE_SONGS),
    DIRECT("shuffle_skull_tokens",                         RSK_SHUFFLE_TOKENS),
    DIRECT("skulls_sun_song",                              RSK_SKULLS_SUNS_SONG),
    DIRECT("shuffle_kokiri_sword",                         RSK_SHUFFLE_KOKIRI_SWORD),
    DIRECT("shuffle_master_sword",                         RSK_SHUFFLE_MASTER_SWORD),
    DIRECT("shuffle_childs_wallet",                        RSK_SHUFFLE_CHILD_WALLET),
    DIRECT("shuffle_tycoon_wallet",                        RSK_INCLUDE_TYCOON_WALLET),
    DIRECT("shuffle_ocarinas",                             RSK_SHUFFLE_OCARINA),
    DIRECT("shuffle_ocarina_buttons",                      RSK_SHUFFLE_OCARINA_BUTTONS),
    DIRECT("shuffle_swim",                                 RSK_SHUFFLE_SWIM),
    DIRECT("shuffle_gerudo_membership_card",               RSK_SHUFFLE_GERUDO_MEMBERSHIP_CARD),
    DIRECT("shuffle_fishing_pole",                         RSK_SHUFFLE_FISHING_POLE),
    DIRECT("shuffle_deku_stick_bag",                       RSK_SHUFFLE_DEKU_STICK_BAG),
    DIRECT("shuffle_deku_nut_bag",                         RSK_SHUFFLE_DEKU_NUT_BAG),
    DIRECT("shuffle_freestanding_items",                   RSK_SHUFFLE_FREESTANDING),
    DIRECT("shuffle_shops",                                RSK_SHOPSANITY),
    DIRECT("shuffle_shops_item_amount",                    RSK_SHOPSANITY_COUNT),
    TABLE ("shuffle_fish",                                 RSK_FISHSANITY, kFishTable),
    DIRECT("shuffle_scrubs",                               RSK_SHUFFLE_SCRUBS),
    DIRECT("shuffle_beehives",                             RSK_SHUFFLE_BEEHIVES),
    DIRECT("shuffle_cows",                                 RSK_SHUFFLE_COWS),
    DIRECT("shuffle_pots",                                 RSK_SHUFFLE_POTS),
    DIRECT("shuffle_crates",                               RSK_SHUFFLE_CRATES),
    DIRECT("shuffle_trees",                                RSK_SHUFFLE_TREES),
    DIRECT("shuffle_grass",                                RSK_SHUFFLE_GRASS),
    DIRECT("shuffle_merchants",                            RSK_SHUFFLE_MERCHANTS),
    DIRECT("shuffle_frog_song_rupees",                     RSK_SHUFFLE_FROG_SONG_RUPEES),
    DIRECT("shuffle_adult_trade_items",                    RSK_SHUFFLE_ADULT_TRADE),
    TABLE ("shuffle_boss_souls",                           RSK_SHUFFLE_BOSS_SOULS, kBossSoulTable),
    DIRECT("shuffle_fountain_fairies",                     RSK_SHUFFLE_FOUNTAIN_FAIRIES),
    DIRECT("shuffle_stone_fairies",                        RSK_SHUFFLE_STONE_FAIRIES),
    DIRECT("shuffle_bean_fairies",                         RSK_SHUFFLE_BEAN_FAIRIES),
    DIRECT("shuffle_song_fairies",                         RSK_SHUFFLE_SONG_FAIRIES),
    TABLE ("shuffle_dungeon_rewards",                      RSK_SHUFFLE_DUNGEON_REWARDS, kDungeonRewardTable),
    TABLE ("shuffle_weird_egg",                            RSK_SHUFFLE_WEIRD_EGG, kWeirdEggTable),
    DIRECT("shuffle_100_gs_reward",                        RSK_SHUFFLE_100_GS_REWARD),
    // Dungeon items
    DIRECT("maps_and_compasses",                           RSK_SHUFFLE_MAPANDCOMPASS),
    DIRECT("small_key_shuffle",                            RSK_KEYSANITY),
    DIRECT("boss_key_shuffle",                             RSK_BOSS_KEYSANITY),
    DIRECT("gerudo_fortress_key_shuffle",                  RSK_GERUDO_KEYS),
    TABLE ("key_rings",                                    RSK_KEYRINGS, kKeyRingsTable),
    DIRECT("key_rings_count",                              RSK_KEYRINGS_RANDOM_COUNT),
    TABLE ("gerudo_fortress_key_ring",                     RSK_KEYRINGS_GERUDO_FORTRESS, kKeyRingForDungeonTable),
    TABLE ("forest_temple_key_ring",                       RSK_KEYRINGS_FOREST_TEMPLE, kKeyRingForDungeonTable),
    TABLE ("fire_temple_key_ring",                         RSK_KEYRINGS_FIRE_TEMPLE, kKeyRingForDungeonTable),
    TABLE ("water_temple_key_ring",                        RSK_KEYRINGS_WATER_TEMPLE, kKeyRingForDungeonTable),
    TABLE ("spirit_temple_key_ring",                       RSK_KEYRINGS_SPIRIT_TEMPLE, kKeyRingForDungeonTable),
    TABLE ("shadow_temple_key_ring",                       RSK_KEYRINGS_SHADOW_TEMPLE, kKeyRingForDungeonTable),
    TABLE ("bottom_of_the_well_key_ring",                  RSK_KEYRINGS_BOTTOM_OF_THE_WELL, kKeyRingForDungeonTable),
    TABLE ("gerudo_training_ground_key_ring",              RSK_KEYRINGS_GTG, kKeyRingForDungeonTable),
    TABLE ("ganons_castle_key_ring",                       RSK_KEYRINGS_GANONS_CASTLE, kKeyRingForDungeonTable),
    // Quality of life and starting inventory
    DIRECT("big_poe_target_count",                         RSK_BIG_POE_COUNT),
    DIRECT("skip_epona_race",                              RSK_SKIP_EPONA_RACE),
    DIRECT("skip_scarecrows_song",                         RSK_STARTING_SCARECROWS_SONG),
    DIRECT("start_with_links_pocket",                      RSK_LINKS_POCKET),
    DIRECT("start_with_kokiri_sword",                      RSK_STARTING_KOKIRI_SWORD),
    DIRECT("start_with_deku_shield",                       RSK_STARTING_DEKU_SHIELD),
    DIRECT("start_with_master_sword",                      RSK_STARTING_MASTER_SWORD),
    DIRECT("start_with_ocarina",                           RSK_STARTING_OCARINA),
    DIRECT("start_with_stick_ammo",                        RSK_STARTING_STICKS),
    DIRECT("start_with_nut_ammo",                          RSK_STARTING_NUTS),
    DIRECT("start_with_magic_beans",                       RSK_STARTING_BEANS),
    DIRECT("start_with_zeldas_lullaby",                    RSK_STARTING_ZELDAS_LULLABY),
    DIRECT("start_with_eponas_song",                       RSK_STARTING_EPONAS_SONG),
    DIRECT("start_with_sarias_song",                       RSK_STARTING_SARIAS_SONG),
    DIRECT("start_with_suns_song",                         RSK_STARTING_SUNS_SONG),
    DIRECT("start_with_song_of_time",                      RSK_STARTING_SONG_OF_TIME),
    DIRECT("start_with_song_of_storms",                    RSK_STARTING_SONG_OF_STORMS),
    DIRECT("start_with_minuet",                            RSK_STARTING_MINUET_OF_FOREST),
    DIRECT("start_with_bolero",                            RSK_STARTING_BOLERO_OF_FIRE),
    DIRECT("start_with_serenade",                          RSK_STARTING_SERENADE_OF_WATER),
    DIRECT("start_with_requiem",                           RSK_STARTING_REQUIEM_OF_SPIRIT),
    DIRECT("start_with_nocturne",                          RSK_STARTING_NOCTURNE_OF_SHADOW),
    DIRECT("start_with_prelude",                           RSK_STARTING_PRELUDE_OF_LIGHT),
    OFFSET("starting_hearts",                              RSK_STARTING_HEARTS, -1),
    DIRECT("full_wallets",                                 RSK_FULL_WALLETS),
    DIRECT("bombchu_bag",                                  RSK_BOMBCHU_BAG),
    DIRECT("bombchu_drops",                                RSK_ENABLE_BOMBCHU_DROPS),
    DIRECT("blue_fire_arrows",                             RSK_BLUE_FIRE_ARROWS),
    DIRECT("sunlight_arrows",                              RSK_SUNLIGHT_ARROWS),
    DIRECT("rocs_feather",                                 RSK_ROCS_FEATHER),
    DIRECT("infinite_upgrades",                            RSK_INFINITE_UPGRADES),
    DIRECT("skeleton_key",                                 RSK_SKELETON_KEY),
    DIRECT("slingbow_break_beehives",                      RSK_SLINGBOW_BREAK_BEEHIVES),
    // Hints
    DIRECT("hint_clarity",                                 RSK_HINT_CLARITY),
    DIRECT("gossip_stone_hints",                           RSK_GOSSIP_STONE_HINTS),
    DIRECT("tot_altar_hint",                               RSK_TOT_ALTAR_HINT),
    DIRECT("ganondorf_hint",                               RSK_GANONDORF_HINT),
    DIRECT("sheik_la_hint",                                RSK_SHEIK_LA_HINT),
    DIRECT("boss_key_hint",                                RSK_BOSS_KEY_HINT),
    DIRECT("dampe_diary_hint",                             RSK_DAMPES_DIARY_HINT),
    DIRECT("greg_hint",                                    RSK_GREG_HINT),
    DIRECT("saria_hint",                                   RSK_SARIA_HINT),
    DIRECT("mido_hint",                                    RSK_MIDO_HINT),
    DIRECT("frog_game_hint",                               RSK_FROGS_HINT),
    DIRECT("ocarina_of_time_hint",                         RSK_OOT_HINT),
    DIRECT("big_goron_hint",                               RSK_BIGGORON_HINT),
    DIRECT("big_poe_hint",                                 RSK_BIG_POES_HINT),
    DIRECT("chicken_hint",                                 RSK_CHICKENS_HINT),
    DIRECT("malon_hint",                                   RSK_MALON_HINT),
    DIRECT("horseback_archery_hint",                       RSK_HBA_HINT),
    DIRECT("fishing_pole_hint",                            RSK_FISHING_POLE_HINT),
    DIRECT("scrub_hints",                                  RSK_SCRUB_TEXT_HINT),
    DIRECT("merchant_hints",                               RSK_MERCHANT_TEXT_HINT),
    DIRECT("gs_10_hint",                                   RSK_KAK_10_SKULLS_HINT),
    DIRECT("gs_20_hint",                                   RSK_KAK_20_SKULLS_HINT),
    DIRECT("gs_30_hint",                                   RSK_KAK_30_SKULLS_HINT),
    DIRECT("gs_40_hint",                                   RSK_KAK_40_SKULLS_HINT),
    DIRECT("gs_50_hint",                                   RSK_KAK_50_SKULLS_HINT),
    DIRECT("gs_100_hint",                                  RSK_KAK_100_SKULLS_HINT),
    DIRECT("mask_shop_hint",                               RSK_MASK_SHOP_HINT),
};
// clang-format on

// 9.3.1 keys of slot_data options that ApSeedBuilder sets with code instead of a rule.
const std::set<RandomizerSettingKey> kHandledInCode = {
    RSK_STARTING_AGE,        RSK_SELECTED_STARTING_AGE, RSK_GANONS_TRIALS,       RSK_TRIAL_COUNT,
    RSK_GANONS_BOSS_KEY,     RSK_GBK_STONE_COUNT,       RSK_GBK_MEDALLION_COUNT, RSK_GBK_REWARD_COUNT,
    RSK_GBK_DUNGEON_COUNT,   RSK_GBK_TOKEN_COUNT,       RSK_GBK_OPTIONS,         RSK_GANONS_SOUL,
    RSK_STARTING_ZELDAS_LETTER, RSK_SHUFFLE_ZELDAS_LETTER, RSK_SHUFFLE_SCARECROWS_SONG,
};

// clang-format off
const std::vector<RandomizerSettingKey> kForcedOff = {
    RSK_SHUFFLE_GRAB,        RSK_SHUFFLE_CLIMB,        RSK_SHUFFLE_CRAWL,       RSK_SHUFFLE_OPEN_CHEST,
    RSK_SHUFFLE_SPEAK,       RSK_SHUFFLE_ZELDAS_LETTER, RSK_SHUFFLE_SCARECROWS_SONG, RSK_SHUFFLE_ROCKS,
    RSK_SHUFFLE_BOULDERS,    RSK_SHUFFLE_BUSHES,       RSK_SHUFFLE_SIGNS,       RSK_SHUFFLE_ICICLES,
    RSK_SHUFFLE_RED_ICE,     RSK_SHUFFLE_WONDER_ITEMS, RSK_SHUFFLE_SILVER,      RSK_SHUFFLE_BUTTERFLY_FAIRIES,
    RSK_SHUFFLE_BEGGAR,      RSK_SHUFFLE_CHEST_MINIGAME, RSK_SHUFFLE_MASKS,     RSK_SHUFFLE_BEAN_SOULS,
    RSK_SHUFFLE_ENTRANCES,   RSK_SHUFFLE_DUNGEON_ENTRANCES, RSK_SHUFFLE_BOSS_ENTRANCES, RSK_SHUFFLE_OVERWORLD_ENTRANCES,
    RSK_SHUFFLE_INTERIOR_ENTRANCES, RSK_SHUFFLE_THIEVES_HIDEOUT_ENTRANCES, RSK_SHUFFLE_GROTTO_ENTRANCES,
    RSK_SHUFFLE_OWL_DROPS,   RSK_SHUFFLE_WARP_SONGS,   RSK_SHUFFLE_OVERWORLD_SPAWNS, RSK_SHUFFLE_GANONS_TOWER_ENTRANCE,
    // Other 9.3.1 options the apworld does not model
    RSK_PROGRESSIVE_GORON_SWORD, RSK_SHOP_SHIELDS_AND_TUNICS_ONLY_REFILL, RSK_EARLY_GRANNYS_SHOP,
};
// clang-format on

// Settings of 9.3.1 that exist in the Randomizer tab but that the apworld cannot take (and that are not in kForcedOff,
// because they only change the game for the player and the builder leaves them at their default). Shop, scrub and
// merchant price rules are one entry each: the whole rule is ignored.
const std::vector<RandomizerSettingKey> kNotRepresentable = {
    RSK_ITEM_POOL,           RSK_BASE_ICE_TRAPS,      RSK_ADDITIONAL_ICE_TRAPS, RSK_ICE_TRAP_PERCENT,
    RSK_SHOPSANITY_PRICES,   RSK_SCRUBS_PRICES,       RSK_MERCHANT_PRICES,      RSK_HINT_DISTRIBUTION,
    RSK_LOACH_HINT,          RSK_WARP_SONG_HINTS,     RSK_SKIP_CHILD_STEALTH,   RSK_SKIP_PLANTING_BEANS,
    RSK_SWORDLESS_EPONA_ITEMS, RSK_BUNNY_HOOD,        RSK_MASKS_AS_ADULT,       RSK_LINKS_POCKET_REWARD,
    RSK_DAMAGE_MULTIPLIER,   RSK_ALL_CHECKS_REACHABLE, RSK_KEYRINGS_CHEST_GAME, RSK_STARTING_SKULLTULA_TOKEN,
    // Starting inventory the apworld takes as start_inventory (a common option the Options page does not edit)
    RSK_STARTING_MEGATON_HAMMER, RSK_STARTING_BOOMERANG,  RSK_STARTING_LENS_OF_TRUTH, RSK_STARTING_DINS_FIRE,
    RSK_STARTING_FARORES_WIND,   RSK_STARTING_NAYRUS_LOVE, RSK_STARTING_FIRE_ARROWS,  RSK_STARTING_ICE_ARROWS,
    RSK_STARTING_LIGHT_ARROWS,   RSK_STARTING_IRON_BOOTS,  RSK_STARTING_HOVER_BOOTS,  RSK_STARTING_HYLIAN_SHIELD,
    RSK_STARTING_MIRROR_SHIELD,  RSK_STARTING_GORON_TUNIC, RSK_STARTING_ZORA_TUNIC,   RSK_STARTING_STONE_OF_AGONY,
    RSK_STARTING_HOOKSHOT,       RSK_STARTING_BOW,         RSK_STARTING_SLINGSHOT,    RSK_STARTING_BOMB_BAG,
    RSK_STARTING_STRENGTH,       RSK_STARTING_SCALE,       RSK_STARTING_WALLET,       RSK_STARTING_MAGIC_METER,
    RSK_STARTING_BOMBCHU_BAG,    RSK_STARTING_BOTTLE_1,    RSK_STARTING_BOTTLE_2,     RSK_STARTING_BOTTLE_3,
    RSK_STARTING_BOTTLE_4,       RSK_STARTING_WEIRD_EGG,   RSK_STARTING_CLAIM_CHECK,  RSK_STARTING_GERUDO_CARD,
    RSK_STARTING_BIGGORON_SWORD, RSK_STARTING_KEATON_MASK, RSK_STARTING_SKULL_MASK,   RSK_STARTING_SPOOKY_MASK,
    RSK_STARTING_BUNNY_HOOD,     RSK_STARTING_GORON_MASK,  RSK_STARTING_ZORA_MASK,    RSK_STARTING_GERUDO_MASK,
    RSK_STARTING_MASK_OF_TRUTH,
};

const std::vector<std::string> kUnmapped = {
    "kakariko_gate",       // 9.3.1 has no closed Kakariko gate setting (it opens with Zelda's letter only)
    "complete_mask_quest", // 9.3.1 removed the mask quest setting
};

const std::map<std::string, std::string> kItemCompat = {
    { "Big Bullet Bag", "Big Deku Seed Bullet Bag" },
    { "Biggest Bullet Bag", "Biggest Deku Seed Bullet Bag" },
    { "Bombchu Inf", "Infinite Bombchus" },
    { "Bomb Bag Inf", "Infinite Bomb Bag" },
    { "Bullet Bag Inf", "Infinite Bullet Bag" },
    { "Quiver Inf", "Infinite Quiver" },
    { "Wallet Inf", "Infinite Wallet" },
    { "Magic Inf", "Infinite Magic Meter" },
    { "Nut Upgrade Inf", "Infinite Nut Capacity" },
    { "Stick Upgrade Inf", "Infinite Stick Capacity" },
    { "Deku Nut Capacity 30", "Deku Nut Capacity (30)" },
    { "Deku Nut Capacity 40", "Deku Nut Capacity (40)" },
    { "Deku Stick Capacity 20", "Deku Stick Capacity (20)" },
    { "Deku Stick Capacity 30", "Deku Stick Capacity (30)" },
    { "Gorons Bracelet", "Goron's Bracelet" },
    { "Magic Single", "Magic Meter" },
    { "Magic Double", "Enhanced Magic Meter" },
    { "Ocarina Of Time", "Ocarina of Time" },
    { "Progressive Bombchu", "Bombchu Bag" },
    { "Treasure Game Green Rupee", "Green Rupee (LOSER)" },
    { "Treasure Game Key Ring", "Chest Game Key Ring" },
    { "Treasure Game Small Key", "Chest Game Small Key" },
};

// Empty on purpose: locations are named after Location::GetName() on both sides. A name that is missing is logged
// by the builder, add the pair here when a real divergence shows up.
const std::map<std::string, std::string> kLocationCompat = {};

// Code points the text boxes can draw besides printable ASCII (community textBoxSupportedCharacters).
const std::set<uint32_t> kExtraCodePoints = {
    0x00A5, 0x203E, 0x00C0, 0x00EE, 0x00C2, 0x00C4, 0x00C7, 0x00C8, 0x00C9, 0x00CA, 0x00CB, 0x00CF,
    0x00D4, 0x00D6, 0x00D9, 0x00DB, 0x00DC, 0x00DF, 0x00E0, 0x00E1, 0x00E2, 0x00E4, 0x00E7, 0x00E8,
    0x00E9, 0x00EA, 0x00EB, 0x00EF, 0x00F4, 0x00F6, 0x00F9, 0x00FB, 0x00FC,
};

bool IsPlainAsciiAllowed(unsigned char c) {
    if (c < 0x20 || c > 0x7E) {
        return false;
    }
    switch (c) {
        case '#':
        case '$':
        case '%':
        case '@':
        case '^':
        case '\\':
        case '~':
            return false;
        default:
            return true;
    }
}

} // namespace

const std::vector<ApOptionRule>& OptionRules() {
    return kRules;
}

const std::vector<std::string>& UnmappedSlotKeys() {
    return kUnmapped;
}

const std::vector<RandomizerSettingKey>& ForcedOffOptions() {
    return kForcedOff;
}

const std::vector<RandomizerSettingKey>& NotRepresentableOptions() {
    return kNotRepresentable;
}

std::optional<int> ToSohIndex(const ApOptionRule& rule, int apValue) {
    switch (rule.kind) {
        case ApValueKind::Direct:
            return apValue;
        case ApValueKind::Offset:
            return apValue + rule.offset;
        case ApValueKind::Table:
            if (apValue < 0 || static_cast<size_t>(apValue) >= rule.tableSize) {
                return std::nullopt;
            }
            return rule.table[apValue];
    }
    return std::nullopt;
}

std::optional<int> ToApValue(const ApOptionRule& rule, int sohIndex) {
    switch (rule.kind) {
        case ApValueKind::Direct:
            return sohIndex;
        case ApValueKind::Offset:
            return sohIndex - rule.offset;
        case ApValueKind::Table:
            for (size_t i = 0; i < rule.tableSize; i++) {
                if (rule.table[i] == sohIndex) {
                    return static_cast<int>(i); // the first match: a repeated entry (boss souls) is split by the caller
                }
            }
            return std::nullopt;
    }
    return std::nullopt;
}

std::string SchemaKey(const ApOptionRule& rule) {
    const std::string slotKey = rule.slotKey;
    return slotKey == "no_logic" ? "true_no_logic" : slotKey;
}

bool IsKnownShuffleOption(RandomizerSettingKey key) {
    static std::set<RandomizerSettingKey> known;
    if (known.empty()) {
        for (const ApOptionRule& rule : kRules) {
            known.insert(rule.key);
        }
        known.insert(kHandledInCode.begin(), kHandledInCode.end());
        known.insert(kForcedOff.begin(), kForcedOff.end());
    }
    return known.contains(key);
}

std::string ItemNameCompat(const std::string& apName) {
    const auto it = kItemCompat.find(apName);
    return it == kItemCompat.end() ? apName : it->second;
}

std::string LocationNameCompat(const std::string& apName) {
    const auto it = kLocationCompat.find(apName);
    return it == kLocationCompat.end() ? apName : it->second;
}

std::string SanitizeName(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (size_t i = 0; i < name.size();) {
        const unsigned char c = static_cast<unsigned char>(name[i]);
        size_t length = 1;
        uint32_t codePoint = c;
        if (c >= 0xF0) {
            length = 4;
            codePoint = c & 0x07;
        } else if (c >= 0xE0) {
            length = 3;
            codePoint = c & 0x0F;
        } else if (c >= 0xC0) {
            length = 2;
            codePoint = c & 0x1F;
        } else if (c >= 0x80) {
            length = 1; // stray continuation byte
            codePoint = 0xFFFFFFFF;
        }
        if (length > 1) {
            if (i + length > name.size()) {
                length = name.size() - i;
                codePoint = 0xFFFFFFFF;
            } else {
                for (size_t k = 1; k < length; k++) {
                    codePoint = (codePoint << 6) | (static_cast<unsigned char>(name[i + k]) & 0x3F);
                }
            }
        }
        if (length == 1 && codePoint < 0x80 && IsPlainAsciiAllowed(c)) {
            out += static_cast<char>(c);
        } else if (length > 1 && kExtraCodePoints.contains(codePoint)) {
            out.append(name, i, length);
        } else {
            out += "[?]";
        }
        i += length;
    }
    return out;
}

std::string PossessiveName(const std::string& player) {
    if (player.empty()) {
        return "Someone's";
    }
    const std::string clean = SanitizeName(player);
    return clean.back() == 's' ? clean + "'" : clean + "'s";
}

} // namespace ApNames
} // namespace Archipelia
