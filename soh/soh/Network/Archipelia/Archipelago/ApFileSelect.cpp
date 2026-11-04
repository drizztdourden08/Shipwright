// Archipelia: keeps a prepared AP seed usable while the player walks through File Select by hand.
//
// The problem: FileChoose_UpdateRandomizer (main menu, quest menu and randomizer menu update functions) clears the
// "spoiler loaded" flag on every frame when no spoiler FILE is selected. ApSeedBuilder::Build sets that flag, so the
// seed was dropped one frame later: "Start Randomizer" stayed greyed out, and a file made anyway was not an AP file.
// The autotest avoids it by building the seed and calling Sram_InitSave in the same frame.
//
// The fix needs no change to the game code. FileChoose_UpdateRandomizer only touches the spoiler flag, never the
// "seed generated" flag, and every consumer (the greyed Start Randomizer entry, the hash drawn on the file select
// screen, Sram_InitSave -> Randomizer_InitSaveFile) accepts either flag. The context itself (placed items, settings,
// hints, hash) is not cleared by that function. So from OnFileChooseMain, while an AP seed is pending and the context
// still holds it, this file keeps the "seed generated" flag set, exactly as a locally generated seed would have it.
// The player's own choices then drive the rest: empty file, Randomizer quest, Start Randomizer, name entry; Sram_InitSave
// builds the file from the AP context and ApSave binds it on load (hash equal to the pending hash).
//
// The flag is ours only while the context holds the AP seed:
//   * another seed took over the context (Generate, a dropped spoiler file): hands off, the player generated it on
//     purpose and the AP seed is no longer in the context (the server panel offers "Use the room's seed again");
//   * a file is loaded, or nothing is pending any more (file bound): the flag is cleared, as before Build.

#include "ApFileSelect.h"

#include "ApInterfaces.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/randomizer/SeedContext.h"
#include "soh/ShipInit.hpp"

namespace Archipelia {
namespace ApFileSelect {

namespace {

bool sFlagIsOurs = false; // we set "seed generated" for the pending seed and nobody has replaced it since

void ReleaseFlag() {
    if (sFlagIsOurs) {
        sFlagIsOurs = false;
        Rando::Context::GetInstance()->SetSeedGenerated(false);
    }
}

// Runs at the top of FileChoose_Main, before the menu update functions, every frame of File Select.
void HandleFileChooseMain(void* gameState) {
    if (!ApSeedBuilder::HasPending()) {
        ReleaseFlag();
        return;
    }
    if (!PendingSeedIsActive()) {
        sFlagIsOurs = false; // the flag now belongs to whatever took over the context
        return;
    }
    const auto ctx = Rando::Context::GetInstance();
    if (!ctx->IsSeedGenerated()) {
        ctx->SetSeedGenerated(true);
    }
    sFlagIsOurs = true;
}

// A file is entered: File Select is over, so the flag must not leak into the next visit (a Randomizer file loaded
// meanwhile replaces the context, which would leave "Start Randomizer" enabled on stale data).
void HandleLoadGame(int32_t fileNum) {
    ReleaseFlag();
}

void RegisterApFileSelect() {
    COND_HOOK(OnFileChooseMain, true, HandleFileChooseMain);
    COND_HOOK(OnLoadGame, true, HandleLoadGame);
}

RegisterShipInitFunc sRegisterApFileSelect(RegisterApFileSelect);

} // namespace

bool PendingSeedIsActive() {
    return ApSeedBuilder::HasPending() &&
           Rando::Context::GetInstance()->hashIconIndexes == ApSeedBuilder::PendingHash();
}

} // namespace ApFileSelect
} // namespace Archipelia
