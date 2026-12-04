// Archipelia autotest: actions the harness asks for after the item receipt (AUTOTEST.md, "Commands").
//
//   check  Marks one real local check as collected through the check-status API every pickup ends in:
//          ItemLocation::SetCheckStatus(RCSHOW_COLLECTED) fires OnRandoSetCheckStatus, which ApGameBridgeChecks turns
//          into ApClient::SendLocationChecks. This is the last step of a chest pickup
//          (RandomizerOnItemReceiveHandler); setting the chest flag instead would also run the get-item queue and
//          animation, which needs Link to stand in the scene and free to act. The check is a Kokiri Forest chest, the
//          first of kCheckCandidates that the server knows as a location of this slot and that is still open. All of
//          them are reachable at game start: Mido's house is never locked, and the Kokiri Sword chest is in the
//          forest itself. Several candidates because a preset can remove one (the sword chest when the sword is a
//          starting item).
//          {"cmd":"check","location":"<AP location name>"} collects that location instead (the same call), when the
//          server knows it as a location of this slot and it is still missing; otherwise actionError says why.
//          Check commands queue and are done one per frame, in order.
//   die    Sets health to 0 once Link is free, as ApGameBridge::PollDeathIn does for a received DeathLink. The game
//          then runs its normal death; the bridge sees the game over state and sends the DeathLink by itself.
//          The death menu that follows (also after an incoming DeathLink) is answered by AnswerDeathMenu: No to "Save?",
//          Yes to "Continue?", so Link respawns and the game over state returns to inactive.
//   goal   Calls ApGameBridge::Impl::ReachGoal, the function the Ganon defeat and the credits scene call; it sends
//          ClientStatus GOAL once per connect.
//
// Death bookkeeping: onDeathLink is wrapped (like the received-item tap) to know a death came in; the rising edge of
// the game over state is then credited to the kill we caused (deathKilled) or to the received death (deathApplied).
// Echo: ApClient shares one 10 s window between sent and received deaths, so the death that a received DeathLink
// causes does not bounce back; the harness checks that no Bounce of this slot follows an incoming death.
//
// Everything runs on the game thread from OnFrame, only while the autotest is active.
#include "Autotest.h"

#include <deque>

#include <libultraship/bridge/consolevariablebridge.h>
#include <spdlog/spdlog.h>

#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/randomizer/SeedContext.h"
#include "soh/Enhancements/randomizer/static_data.h"
#include "soh/Network/Archipelia/Archipelago/ApClient.h"
#include "soh/Network/Archipelia/Archipelago/ApGameBridge.h"
#include "soh/Network/Archipelia/Archipelago/ApSave.h"
#include "soh/Network/Archipelia/Options/ApCVars.h"

extern "C" {
#include <z64.h>
#include "functions.h"
#include "variables.h"
extern PlayState* gPlayState;
}

namespace Archipelia::Autotest {

namespace {

// Kokiri Forest chests that are reachable at game start, in order of preference (see the header comment). These are the
// area-prefixed location names the oot_soh world and ApClient use (Location::GetName()), not the short spoiler names.
constexpr const char* kCheckCandidates[] = { "KF Mido Top Left Chest", "KF Mido Top Right Chest",
                                             "KF Mido Bottom Left Chest", "KF Mido Bottom Right Chest",
                                             "KF Kokiri Sword Chest" };

std::deque<std::string> sChecks; // queued check commands: a location name, or empty for the default Kokiri Forest chest
bool sDiePending = false;
bool sGoalPending = false;

std::string sCheckName;   // the check we collected last, empty until then
std::vector<std::string> sChecksCollected; // every check we collected, in order
std::string sActionError; // why an action could not be done, empty otherwise

bool sKillOpen = false;     // we set health to 0 and the death has not started yet
bool sKilled = false;       // a death started that we caused
bool sReceiveOpen = false;  // a DeathLink came in and its death has not started yet
bool sReceived = false;     // a DeathLink came in
bool sApplied = false;      // a death started that a received DeathLink caused
bool sDying = false;        // the game over state is not inactive
bool sGoalTriggered = false;
std::string sDeathSource;

void (*sForward)(const std::string& source, const std::string& cause) = nullptr; // the callback we wrapped

void DeathTap(const std::string& source, const std::string& cause) {
    sReceived = true;
    sReceiveOpen = true;
    sDeathSource = source;
    if (sForward != nullptr) {
        sForward(source, cause);
    }
}

void InstallDeathTap() {
    ApClient& client = ApClient::GetInstance();
    ApBridgeCallbacks bridge = client.GetBridge();
    if (bridge.onDeathLink == DeathTap || bridge.onDeathLink == nullptr) {
        return; // already ours, or ApGameBridge has not installed its set yet
    }
    sForward = bridge.onDeathLink;
    bridge.onDeathLink = DeathTap;
    client.SetBridge(bridge);
}

bool GameReady() {
    return ApGameBridge::Impl::InGame() && gPlayState != nullptr && ApClient::GetInstance().IsSlotConnected();
}

// Collects `name` when the server knows it as a location of this slot and it is still missing. Sets sActionError when not
// (`why` is filled for a named request); returns false then.
bool Collect(const std::string& name, std::string* why) {
    const ApClient& client = ApClient::GetInstance();
    const ApSnapshot& snapshot = client.GetSnapshot();
    if (client.GetLocationId(name) < 0) {
        *why = "not a location of this slot";
        return false;
    }
    if (snapshot.missingLocations.count(name) == 0) {
        *why = "already checked";
        return false;
    }
    const auto it = Rando::StaticData::locationNameToEnum.find(name);
    if (it == Rando::StaticData::locationNameToEnum.end() || it->second == RC_UNKNOWN_CHECK) {
        *why = "unknown to the game";
        return false;
    }
    Rando::ItemLocation* location = Rando::Context::GetInstance()->GetItemLocation(it->second);
    if (location->HasObtained()) {
        *why = "already obtained in the game";
        return false;
    }
    sCheckName = name;
    sChecksCollected.push_back(name);
    SPDLOG_INFO("[Archipelia] autotest: collecting the check \"{}\"", name);
    location->SetCheckStatus(RCSHOW_COLLECTED);
    return true;
}

void DoCheck(const std::string& requested) {
    std::string why;
    if (!requested.empty()) {
        if (!Collect(requested, &why)) {
            sActionError = "check \"" + requested + "\": " + why;
            SPDLOG_ERROR("[Archipelia] autotest: {}", sActionError);
        }
        return;
    }
    for (const char* candidate : kCheckCandidates) {
        if (Collect(candidate, &why)) {
            return;
        }
    }
    sActionError = "check: no Kokiri Forest chest is open and known to the server as a location of this slot";
    SPDLOG_ERROR("[Archipelia] autotest: {}", sActionError);
}

bool CanKill() {
    return gPlayState->gameOverCtx.state == GAMEOVER_INACTIVE && !GameInteractor::IsGameplayPaused() &&
           CVarGetInteger(CVAR_AP_DEATH_LINK, 0) != 0;
}

void WatchDeath() {
    const bool dying = ApGameBridge::Impl::InGame() && gPlayState != nullptr &&
                       gPlayState->gameOverCtx.state != GAMEOVER_INACTIVE;
    if (dying && !sDying) {
        if (sKillOpen) {
            sKillOpen = false;
            sKilled = true;
        } else if (sReceiveOpen) {
            sReceiveOpen = false;
            sApplied = true;
        }
    }
    sDying = dying;
}

// Death menu. After the game over, GameOverContext sits in GAMEOVER_DEATH_MENU and KaleidoScope_Update (pauseCtx.state)
// waits for A on play->state.input[0], first on "Save?" (state 0xE: promptChoice 0 = Yes saves, nonzero = No goes on),
// then on "Continue?" (state 0x10: promptChoice 0 = Yes, which respawns at 0x11; nonzero quits to the title). The
// kaleido code reads input->press.button, which PadMgr_RequestPadData overwrites at the start of every frame, so the
// press is added at OnGameStateMainStart (after that read, before Play_Update), the way PauseBufferInputs does. It is
// the same input a button press produces, for one frame. Nothing is saved: "Save?" is answered No.
// Answering "Save?" also does gameOverCtx->state++ (GAMEOVER_DEATH_MENU + 1, an unnamed state that GameOver_Update
// ignores and that lasts until the respawn reloads the scene), so "Continue?" is shown past GAMEOVER_DEATH_MENU: the
// hook accepts every death menu state below GAMEOVER_REVIVE_START.
constexpr int16_t kPauseDeathSave = 0xE;     // "Save?"
constexpr int16_t kPauseDeathContinue = 0x10; // "Continue?"

int16_t sLastAnswered = -1; // the pause state we last pressed A in, to log each prompt once

void AnswerDeathMenu() {
    if (!ApGameBridge::Impl::InGame() || gPlayState == nullptr ||
        gPlayState->gameOverCtx.state < GAMEOVER_DEATH_MENU ||
        gPlayState->gameOverCtx.state >= GAMEOVER_REVIVE_START) {
        sLastAnswered = -1;
        return;
    }
    PauseContext* pauseCtx = &gPlayState->pauseCtx;
    if (pauseCtx->state == kPauseDeathSave) {
        pauseCtx->promptChoice = 4; // No (the value the cursor takes): the cursor stays where the player would put it before pressing A
    } else if (pauseCtx->state == kPauseDeathContinue) {
        pauseCtx->promptChoice = 0; // Yes
    } else {
        return;
    }
    gPlayState->state.input[0].press.button |= BTN_A;
    if (sLastAnswered == pauseCtx->state) {
        return;
    }
    sLastAnswered = pauseCtx->state;
    SPDLOG_INFO("[Archipelia] autotest: death menu state {:#x}, pressing A on {}", static_cast<int>(pauseCtx->state),
                pauseCtx->promptChoice == 0 ? "Yes (continue)" : "No (do not save)");
}

} // namespace

void InstallDeathMenuHook() {
    GameInteractor::Instance->RegisterGameHook<GameInteractor::OnGameStateMainStart>(AnswerDeathMenu);
}

bool HandleAction(const std::string& name, const Json& command) {
    if (name == "check") {
        sChecks.push_back(command.value("location", std::string()));
    } else if (name == "die") {
        sDiePending = true;
    } else if (name == "goal") {
        sGoalPending = true;
    } else {
        return false;
    }
    SPDLOG_INFO("[Archipelia] autotest: action \"{}\" queued", name);
    return true;
}

void TickActions() {
    InstallDeathTap();
    WatchDeath();
    if (!GameReady()) {
        return;
    }
    if (!sChecks.empty() && ApClient::GetInstance().GetState() == ApState::Ready) {
        const std::string requested = sChecks.front();
        sChecks.pop_front();
        DoCheck(requested);
    }
    if (sDiePending && CanKill()) {
        sDiePending = false;
        sKillOpen = true;
        gSaveContext.health = 0;
        SPDLOG_INFO("[Archipelia] autotest: health set to 0");
    }
    if (sGoalPending) {
        sGoalPending = false;
        sGoalTriggered = true;
        ApGameBridge::Impl::ReachGoal();
    }
}

Json ActionsResult() {
    Json result = Json::object();
    result["checkCollected"] = sCheckName.empty() ? Json(nullptr) : Json(sCheckName);
    result["checksCollected"] = sChecksCollected;
    result["deathKilled"] = sKilled;
    result["deathReceived"] = sReceived;
    result["deathApplied"] = sApplied;
    result["deathSource"] = sDeathSource;
    result["dying"] = sDying;
    result["goalTriggered"] = sGoalTriggered;
    result["actionError"] = sActionError.empty() ? Json(nullptr) : Json(sActionError);
    return result;
}

} // namespace Archipelia::Autotest
