// Archipelia: seed builder entry points.
//
// Turns a ready ApSnapshot into the state of a loaded spoiler file, using only the public Rando::Context API:
//   1. reset the context (items, hints, overrides, dungeons, entrances)
//   2. options from slot_data (ApSeedBuilderOptions.cpp)
//   3. scouted items, prices, ice trap disguises (ApSeedBuilderItems.cpp)
//   4. hints (ApHints.cpp)
//   5. seed, hash, SetSpoilerLoaded(true), so Sram_InitSave takes the spoiler path and Randomizer_InitSaveFile runs.
// The behaviour follows ParseArchipelago of the community client jeromkiller/Shipwright_archipellago (Harkipellago).

#include "ApSeedBuilder.h"

#include <cstdio>
#include <memory>

#include <spdlog/spdlog.h>

#include "ApHints.h"
#include "soh/Enhancements/randomizer/SeedContext.h"
#include "soh/Enhancements/randomizer/dungeon.h"
#include "soh/Enhancements/randomizer/entrance.h"
#include "soh/Enhancements/randomizer/rng.h"
#include "soh/Enhancements/randomizer/static_data.h"
#include "soh/Enhancements/randomizer/trial.h"

namespace Archipelia {
namespace ApSeedBuilder {

namespace {

std::unique_ptr<ApSnapshot> sPending;
std::array<uint8_t, 5> sPendingHash = {};

bool Fail(std::string* error, const std::string& message) {
    SPDLOG_ERROR("[Archipelia] seed builder: {}", message);
    if (error != nullptr) {
        *error = message;
    }
    return false;
}

// FNV-1a, 32 bit.
uint32_t Fnv1a(const std::string& text) {
    uint32_t hash = 2166136261u;
    for (const unsigned char c : text) {
        hash ^= c;
        hash *= 16777619u;
    }
    return hash;
}

// "1.4.2" -> major 1, minor 4. False when the text is not a version.
bool ParseVersion(const nlohmann::json& value, int* major, int* minor) {
    if (!value.is_string()) {
        return false;
    }
    return std::sscanf(value.get<std::string>().c_str(), "%d.%d", major, minor) == 2;
}

// Clears everything a previous seed or a normal rando file left in the context.
void ResetContext() {
    const auto ctx = Rando::Context::GetInstance();
    ctx->SetSeedGenerated(false);
    ctx->SetSpoilerLoaded(false);
    ctx->allLocations.clear();
    ctx->overworldLocations.clear();
    ctx->overrides.clear();
    ctx->iceTrapModels.clear();
    ctx->possibleIceTrapModels.clear();
    ctx->playthroughLocations.clear();
    ctx->everyPossibleLocation.clear();
    ctx->ClearItemLocations();
    ctx->HintReset();
    ctx->GetDungeons()->ClearAllMQ();
    for (Rando::DungeonInfo* dungeon : ctx->GetDungeons()->GetDungeonList()) {
        dungeon->ClearKeyRing();
    }
    ctx->GetTrials()->SkipAll();
    ctx->GetEntranceShuffler()->UnshuffleAllEntrances();
    ctx->GBKCondition(RO_CHECK_TRIGGER_NONE);
    ctx->GanonsSoulCondition(RO_CHECK_TRIGGER_NONE);
    ctx->WinCondition(RO_WINCON_DEFEAT_GANON);
}

} // namespace

namespace Detail {

std::array<uint8_t, 5> DeriveHash(const ApSnapshot& snapshot, std::string* hashText) {
    const std::string base = snapshot.roomSeed + "|" + snapshot.slotName + "|" +
                             std::to_string(snapshot.slotData.value("archipelago_seed", 0u));
    std::array<uint8_t, 5> icons = {};
    for (size_t i = 0; i < icons.size(); i++) {
        icons[i] = static_cast<uint8_t>(Fnv1a(base + "#" + std::to_string(i)) % 100); // 100 seed textures
    }
    if (hashText != nullptr) {
        *hashText = std::to_string(Fnv1a(base));
    }
    return icons;
}

} // namespace Detail

bool Build(const ApSnapshot& snapshot, std::string* error) {
    if (!snapshot.ready) {
        return Fail(error, "the snapshot is not ready");
    }
    if (!snapshot.slotData.is_object()) {
        return Fail(error, "slot_data is not an object");
    }
    int major = 0;
    int minor = 0;
    if (!ParseVersion(snapshot.slotData.value("apworld_version", nlohmann::json()), &major, &minor)) {
        return Fail(error, "slot_data has no apworld_version");
    }
    if (major != kApWorldMajor || minor != kApWorldMinor) {
        return Fail(error, "the apworld is version " + std::to_string(major) + "." + std::to_string(minor) +
                               ", this build needs " + std::to_string(kApWorldMajor) + "." +
                               std::to_string(kApWorldMinor));
    }
    if (!snapshot.slotData.contains("archipelago_seed") || !snapshot.slotData["archipelago_seed"].is_number()) {
        return Fail(error, "slot_data has no archipelago_seed");
    }

    const auto ctx = Rando::Context::GetInstance();
    ResetContext();

    // Everything random below (ice trap disguises, ambiguous hint groups, stone picks) derives from this.
    const uint32_t seed = snapshot.slotData["archipelago_seed"].get<uint32_t>();
    ctx->SetSeed(seed);
    ctx->SetSeedString(snapshot.roomSeed);
    Random_Init(seed);

    std::string stepError;
    if (!Detail::ApplyOptions(snapshot, &stepError)) {
        return Fail(error, stepError);
    }
    if (!Detail::PlaceItems(snapshot, &stepError)) {
        return Fail(error, stepError);
    }
    ApHints::BuildHints(snapshot);

    std::string hashText;
    ctx->hashIconIndexes = Detail::DeriveHash(snapshot, &hashText);
    ctx->SetHash(hashText);
    ctx->SetSpoilerLoaded(true);
    ctx->SetSeedGenerated(false);

    sPending = std::make_unique<ApSnapshot>(snapshot);
    sPendingHash = ctx->hashIconIndexes;
    SPDLOG_INFO("[Archipelia] seed built for slot {} (room {}), hash {}", snapshot.slotName, snapshot.roomSeed,
                hashText);
    return true;
}

bool HasPending() {
    return sPending != nullptr;
}

std::array<uint8_t, 5> PendingHash() {
    return sPendingHash;
}

const ApSnapshot* PendingSnapshot() {
    return sPending.get();
}

void ClearPending() {
    sPending.reset();
    sPendingHash = {};
}

} // namespace ApSeedBuilder
} // namespace Archipelia
