// Archipelia: in-game bridge of the Archipelago server mode (port plan, batch B4). Registration and the parts that do
// not belong to items, checks, hints or texts: bridge callbacks, connect edge, goal, DeathLink, Anchor sync, data
// storage. See ApGameBridge.h for the file layout.
//
// Behaviour reference: jeromkiller/Shipwright_archipellago (Harkipellago), soh/soh/Network/Archipelago/. No code is
// copied from it.
//
// Registration: one ShipInit function, run at boot and again from ShipInit::Init("IS_ARCHIPELIA") (fired by ApSave when
// a file is bound or left). Everything that touches the game is hooked only while ApSave::IsBound() is true. The bridge
// callbacks are installed once, on one ApBridgeCallbacks that also carries ApSave's two callbacks. OnLoadGame is never
// hooked from here: this function runs inside that dispatch.
#include "ApGameBridge.h"

#include <set>

#include <libultraship/bridge/consolevariablebridge.h>
#include <spdlog/spdlog.h>

#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Network/Anchor/Anchor.h"
#include "soh/Network/Archipelia/Archipelago/ApClient.h"
#include "soh/Network/Archipelia/Archipelago/ApSave.h"
#include "soh/Network/Archipelia/Options/ApCVars.h"
#include "soh/Notification/Notification.h"
#include "soh/ShipInit.hpp"
#include "soh/cvar_prefixes.h"

extern "C" {
#include <z64.h>
#include "functions.h"
#include "variables.h"
extern PlayState* gPlayState;
}

namespace Archipelia {
namespace ApGameBridge {
namespace {

bool sBridgeInstalled = false;
bool sWasBound = false;
bool sNeedResync = false;   // a bound file just loaded: resync once the play state exists
bool sWasReady = false;     // edge detector for ApState::Ready
bool sGoalReached = false;  // the goal triggered on this file, resent on every connect
bool sWasDead = false;      // edge detector for the death animation
int sDeathLinkApplied = -1; // value last handed to ApClient::SetDeathLink, -1 = none yet

bool sDeathPending = false;
int sDeathAge = 0;
std::string sDeathSource;
std::string sDeathCause;

constexpr int kDeathPatienceFrames = 400; // about 20 s of update frames, then the received death is dropped

void ResetSession() {
    sNeedResync = ApSave::IsBound();
    sWasReady = false;
    sGoalReached = false;
    sWasDead = false;
    sDeathLinkApplied = -1;
    sDeathPending = false;
    Impl::ResyncItems(false);
}

void OnBridgeDisconnected() {
    sWasReady = false;
}

// Called once per connect (state became Ready while a file is playing).
void OnConnected() {
    ApClient& client = ApClient::GetInstance();
    sDeathLinkApplied = -1;
    Impl::ResendObtainedChecks();

    const ApSnapshot& snapshot = client.GetSnapshot();
    Impl::QueueExternalChecks(std::vector<std::string>(snapshot.checkedLocations.begin(),
                                                       snapshot.checkedLocations.end()));
    if (sGoalReached || Impl::WinConditionObtained()) {
        Impl::ReachGoal();
    }
    if (gPlayState != nullptr) {
        client.SetDataStorage("scene", gPlayState->sceneNum);
    }
}

// Anchor and the AP items must not both hand out items. Forced off while connected, as the community client does.
void KeepAnchorItemSyncOff() {
    if (CVarGetInteger(CVAR_REMOTE_ANCHOR("RoomSettings.SyncItemsAndFlags"), 0) != 0) {
        CVarSetInteger(CVAR_REMOTE_ANCHOR("RoomSettings.SyncItemsAndFlags"), 0);
    }
    if (Anchor::Instance != nullptr && Anchor::Instance->roomState.syncItemsAndFlags != 0) {
        Anchor::Instance->roomState.syncItemsAndFlags = 0;
    }
}

void SyncDeathLinkOption() {
    const int wanted = CVarGetInteger(CVAR_AP_DEATH_LINK, 0) ? 1 : 0;
    if (wanted != sDeathLinkApplied) {
        sDeathLinkApplied = wanted;
        ApClient::GetInstance().SetDeathLink(wanted != 0);
    }
}

// Outgoing DeathLink: the first frame the game over state is in the death range. The player sets
// GAMEOVER_DEATH_START and GameOver_Update moves it on to DEATH_WAIT_GROUND inside the same Play_Update, while this
// hook (OnGameFrameUpdate, run at the end of the frame) only ever sees the later states, so START itself is never
// visible here. A fairy revive uses the REVIVE_* states (>= 20) and is not a death. A death caused by a received
// DeathLink does not bounce back because ApClient shares the echo window.
void PollDeathOut() {
    if (gPlayState == nullptr) {
        sWasDead = false;
        return;
    }
    const GameOverState state = static_cast<GameOverState>(gPlayState->gameOverCtx.state);
    const bool dead = state >= GAMEOVER_DEATH_START && state <= GAMEOVER_DEATH_MENU;
    if (dead && !sWasDead && CVarGetInteger(CVAR_AP_DEATH_LINK, 0)) {
        ApClient& client = ApClient::GetInstance();
        if (client.SendDeathLink(client.GetPlayerAlias(client.GetSlot()) + " was shipwrecked by King Harkinian.")) {
            Impl::Notify("", "Sending DeathLink", "");
        }
    }
    sWasDead = dead;
}

// Incoming DeathLink: applied when the player is free, dropped after a while.
void PollDeathIn() {
    if (!sDeathPending) {
        return;
    }
    if (!Impl::InGame() || ++sDeathAge > kDeathPatienceFrames) {
        sDeathPending = false;
        return;
    }
    if (GameInteractor::IsGameplayPaused()) {
        return;
    }
    sDeathPending = false;
    if (gPlayState->gameOverCtx.state != GAMEOVER_INACTIVE) {
        return; // already dying
    }
    gSaveContext.health = 0;
    Impl::Notify(sDeathSource + " died.", sDeathCause.empty() ? "" : " Cause:", sDeathCause);
}

void OnFrame() {
    ApClient& client = ApClient::GetInstance();
    if (client.IsSlotConnected()) {
        KeepAnchorItemSyncOff();
        SyncDeathLinkOption();
    }

    const bool ready = client.GetState() == ApState::Ready;
    if (!ready) {
        sWasReady = false;
    }
    if (!Impl::InGame()) {
        sWasDead = false; // a reloaded file starts alive
        return;
    }
    if (sNeedResync) {
        sNeedResync = false;
        Impl::ResyncItems(true);
        if (ready) {
            sWasReady = false; // run the connect actions again for the newly loaded file
        }
    }
    if (ready && !sWasReady) {
        sWasReady = true;
        OnConnected();
    }
    PollDeathOut();
    PollDeathIn();
}

void OnSceneCommands(int16_t sceneNum) {
    ApClient::GetInstance().SetDataStorage("scene", sceneNum);
    // Goal when warped to the end credits cutscene.
    if (sceneNum == SCENE_CHAMBER_OF_THE_SAGES && gSaveContext.cutsceneIndex == 0xFFF2) {
        Impl::ReachGoal();
    }
}

void InitApGameBridge() {
    if (!sBridgeInstalled) {
        sBridgeInstalled = true;
        ApBridgeCallbacks bridge;
        ApSave::FillBridge(bridge); // onSlotConnected, onSnapshotReady
        bridge.onItemsReceived = ApGameBridge::OnItemsReceived;
        bridge.onLocationsChecked = ApGameBridge::OnLocationsChecked;
        bridge.onDeathLink = ApGameBridge::ApplyDeath;
        bridge.onDisconnected = OnBridgeDisconnected;
        ApClient::GetInstance().SetBridge(bridge);
    }

    const bool bound = ApSave::IsBound();
    if (bound != sWasBound) {
        sWasBound = bound;
        ResetSession();
    }

    COND_HOOK(OnGameFrameUpdate, bound, OnFrame);
    COND_HOOK(AfterSceneCommands, bound, OnSceneCommands);
    COND_ID_HOOK(OnBossDefeat, ACTOR_BOSS_GANON2, bound, [](void* actor) { Impl::ReachGoal(); });
    Impl::RegisterItems(bound);
    Impl::RegisterChecks(bound);
    Impl::RegisterHints(bound);
    Impl::RegisterTexts(bound);
}

RegisterShipInitFunc sInitFunc(InitApGameBridge, { "IS_ARCHIPELIA" });

} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Shared helpers
// ---------------------------------------------------------------------------------------------------------------------

namespace Impl {

bool InGame() {
    return ApSave::IsBound() && GameInteractor::IsSaveLoaded();
}

void Notify(const std::string& prefix, const std::string& message, const std::string& suffix) {
    Notification::Emit({ .prefix = prefix, .message = message, .suffix = suffix });
}

const char* ColorFor(unsigned flags) {
    if (flags & AP_FLAG_PROGRESSION) {
        return "%p";
    }
    if (flags & AP_FLAG_TRAP) {
        return "%r";
    }
    if (flags & AP_FLAG_USEFUL) {
        return "%b";
    }
    return "%c";
}

std::string SanitizeName(const std::string& name) {
    // Glyphs of the text box font without the control characters of the message format (# $ % & @ ^ ~ \).
    // Table from https://wiki.cloudmodding.com/oot/Text_Format#Non-Japanese_Text
    static const std::set<uint32_t> sAccented = { 0xC0, 0xC2, 0xC4, 0xC7, 0xC8, 0xC9, 0xCA, 0xCB, 0xCF, 0xD4, 0xD6,
                                                  0xD9, 0xDB, 0xDC, 0xDF, 0xE0, 0xE1, 0xE2, 0xE4, 0xE7, 0xE8, 0xE9,
                                                  0xEA, 0xEB, 0xEE, 0xEF, 0xF4, 0xF6, 0xF9, 0xFB, 0xFC };
    static const std::string sAscii = " !\"'()*+,-./0123456789:;<=>?"
                                      "ABCDEFGHIJKLMNOPQRSTUVWXYZ[]_`abcdefghijklmnopqrstuvwxyz{|}";
    std::string out;
    for (size_t i = 0; i < name.size();) {
        const unsigned char c = static_cast<unsigned char>(name[i]);
        size_t width = 1;
        uint32_t codepoint = c;
        if (c >= 0xF0) {
            width = 4;
            codepoint = c & 0x07;
        } else if (c >= 0xE0) {
            width = 3;
            codepoint = c & 0x0F;
        } else if (c >= 0xC0) {
            width = 2;
            codepoint = c & 0x1F;
        }
        if (i + width > name.size()) {
            width = name.size() - i;
        }
        for (size_t k = 1; k < width; k++) {
            codepoint = (codepoint << 6) | (static_cast<unsigned char>(name[i + k]) & 0x3F);
        }
        const bool supported =
            width == 1 ? sAscii.find(static_cast<char>(c)) != std::string::npos : sAccented.count(codepoint) != 0;
        out += supported ? name.substr(i, width) : std::string("[?]");
        i += width;
    }
    return out;
}

void ReachGoal() {
    sGoalReached = true;
    if (ApClient::GetInstance().SendGoal()) {
        SPDLOG_INFO("Archipelia: goal sent");
    }
}

} // namespace Impl

// ---------------------------------------------------------------------------------------------------------------------
// Public entry points (ApInterfaces.h)
// ---------------------------------------------------------------------------------------------------------------------

void ApplyDeath(const std::string& source, const std::string& cause) {
    if (!ApSave::IsBound() || !CVarGetInteger(CVAR_AP_DEATH_LINK, 0)) {
        return;
    }
    sDeathPending = true;
    sDeathAge = 0;
    sDeathSource = Impl::SanitizeName(source);
    sDeathCause = Impl::SanitizeName(cause);
}

} // namespace ApGameBridge
} // namespace Archipelia
