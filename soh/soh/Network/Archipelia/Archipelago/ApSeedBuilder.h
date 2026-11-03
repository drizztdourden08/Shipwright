#pragma once

// Archipelia: seed builder. The public contract (Build, HasPending, PendingHash, PendingSnapshot, ClearPending) is
// declared in ApInterfaces.h. This header adds the steps Build runs and the fixture loader, so ApSeedBuilder*.cpp and
// ApHints.cpp can share them.
//
// Build runs once, when a file is created from a ready snapshot. The rando save then keeps the result (placed items,
// settings, hints), so loading the file does not call Build again.

#ifdef __cplusplus

#include <array>
#include <cstdint>
#include <string>

#include "ApInterfaces.h"

namespace Archipelia {
namespace ApSeedBuilder {

// Parses a snapshot JSON fixture (shape described in tests/archipelia/fixtures/README.txt: the ApSnapshot field names).
// ready is set to true on success.
bool LoadSnapshotFromJson(const nlohmann::json& json, ApSnapshot* out, std::string* error);
bool LoadSnapshotFromFile(const std::string& path, ApSnapshot* out, std::string* error);

// Registers the debug console command "ap_build_fixture <file>" (ApSeedBuilderFixture.cpp). Runs at ShipInit.
void RegisterFixtureCommand();

namespace Detail {

// Reads slot_data into the context options, dungeons, trials and tricks. ApSeedBuilderOptions.cpp.
bool ApplyOptions(const ApSnapshot& snapshot, std::string* error);
// Places the scouted items, prices, vanilla shop items, ice trap disguises. ApSeedBuilderItems.cpp.
bool PlaceItems(const ApSnapshot& snapshot, std::string* error);

// Deterministic 5 icon hash and numeric hash text from the room seed, slot name and archipelago_seed.
std::array<uint8_t, 5> DeriveHash(const ApSnapshot& snapshot, std::string* hashText);

} // namespace Detail
} // namespace ApSeedBuilder

} // namespace Archipelia

#endif // __cplusplus
