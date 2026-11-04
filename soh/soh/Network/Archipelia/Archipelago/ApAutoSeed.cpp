// Archipelia: builds the room's seed on the game thread, with the menu open or closed.
//
// From OnFileChooseMain (every frame of File Select, so a save is never loaded then): once the client snapshot is ready
// and the file is not bound, ApSeedBuilder::Build runs once for that room seed. ApFileSelect.cpp then keeps the seed
// usable while the player walks through File Select. A player who is in a save when the room connects gets the build
// when they are back on File Select.
//
// Once per room seed: the key of the snapshot that was handled (built or failed) is remembered. When the player later
// generates another seed, the pending seed is no longer active but the key still matches, so nothing is rebuilt; only
// BuildAgain (a button) forgets the key.

#include "ApAutoSeed.h"

#include "ApClient.h"
#include "ApInterfaces.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/ShipInit.hpp"

namespace Archipelia {
namespace ApAutoSeed {

namespace {

std::string sHandledKey; // the room seed that was built (or failed) already
std::string sError;

std::string KeyOf(const ApSnapshot& snapshot) {
    return snapshot.roomSeed + "|" + snapshot.slotName + "|" + snapshot.uri;
}

void HandleFileChooseMain(void* gameState) {
    const ApClient& client = ApClient::GetInstance();
    if (!client.IsSnapshotReady() || ApSave::IsBound() || GameInteractor::IsSaveLoaded()) {
        return;
    }
    const std::string key = KeyOf(client.GetSnapshot());
    if (key == sHandledKey) {
        return;
    }
    sHandledKey = key; // also after a failure: no retry every frame, "Try again" asks for one
    std::string error;
    if (ApSeedBuilder::Build(client.GetSnapshot(), &error)) {
        sError.clear();
    } else {
        sError = error.empty() ? "The room data could not be turned into a seed." : error;
    }
}

void RegisterApAutoSeed() {
    COND_HOOK(OnFileChooseMain, true, HandleFileChooseMain);
}

RegisterShipInitFunc sRegisterApAutoSeed(RegisterApAutoSeed);

} // namespace

const std::string& LastError() {
    return sError;
}

void BuildAgain() {
    sHandledKey.clear();
    sError.clear();
}

} // namespace ApAutoSeed
} // namespace Archipelia
