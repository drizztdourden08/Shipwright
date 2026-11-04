#pragma once

// Archipelia: builds the room's seed by itself (ApSeedBuilder::Build), so the player never presses "Prepare seed". See
// ApAutoSeed.cpp.

#ifdef __cplusplus

#include <string>

namespace Archipelia {
namespace ApAutoSeed {

// The reason the last automatic build failed; empty when it did not.
const std::string& LastError();

// Builds the room's seed again at the next frame of File Select, even though this room's seed was already handled
// (the "Try again" and "Use the room's seed again" buttons).
void BuildAgain();

} // namespace ApAutoSeed
} // namespace Archipelia

#endif // __cplusplus
