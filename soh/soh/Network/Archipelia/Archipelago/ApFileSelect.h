#pragma once

// Archipelia: keeps a prepared AP seed usable on the File Select screen. See ApFileSelect.cpp.

#ifdef __cplusplus

namespace Archipelia {
namespace ApFileSelect {

// True when a seed is pending (ApSeedBuilder::Build ran) and the Rando::Context still holds it. False once something
// else replaced the context (a generated seed, a dropped spoiler file, a loaded Randomizer file); the player then
// can ask for the room's seed again (ApAutoSeed::BuildAgain).
bool PendingSeedIsActive();

} // namespace ApFileSelect
} // namespace Archipelia

#endif // __cplusplus
