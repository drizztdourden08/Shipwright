// Archipelia autotest: the file select path of a human player (config "fileSelect": "human", board I-9 AC4).
//
// The direct path (AutotestFileSelect.cpp) performs the calls the File Select screens end in. This one performs none of
// them: it presses buttons on controller 0 and lets FileChoose_Main do everything, so the code that runs is exactly what a
// player gets. The only calls that are not button presses are the ones a player does elsewhere:
//
//   * ApSeedBuilder::Build(snapshot)  what the automatic build (ApAutoSeed) calls; used only if it has not run (ApServerPanel.cpp
//                                     DrawSeedBanner), once the AP snapshot is ready. ApFileSelect.cpp then keeps the
//                                     prepared seed alive while the presses walk through File Select; the run checks that
//                                     it still is (PendingSeedIsActive) before Start Randomizer.
//   * "Got it, just let me play!"     the preset modal of Start Randomizer (a fresh config shows it once) is dismissed the
//                                     way that button does it, because an ImGui modal cannot take a controller press.
//   * gEnhancements.LinkDefaultName   boot CVar of Autotest.cpp for this mode: a player's "Link" name is one of the
//                                     game's options, and typing it by hand adds nothing to the proof.
//
// Injection: like the death menu (AutotestActions.cpp) the press is added to controller 0's input for one frame. File
// Select reads input->press.button and input->rel.stick_x/y at the top of FileChoose_Main after OnFileChooseMain, so the hook
// writes them there. One press per kGapFrames frames (File Select runs at the game's 20 Hz), decided from what the menu
// shows (menuMode, configMode, selectMode and the cursors), never from a timer alone:
//
//   main menu           stick down/up to the target file, A                     (empty file: opens the quest menu)
//   quest menu          stick right until the Randomizer quest shows, A
//   randomizer menu     cursor on Start Randomizer (stick up if it is not), A
//   name entry          START (cursor to END), A on END with the name "Link"    (Sram_InitSave makes the file)
//   main menu           A on the new file                                        (select mode)
//   confirm screen      A on Yes                                                 (FileChoose_LoadGame)
//
// Checks: the file the game made is a Randomizer file (quest), and once the save is loaded ApSave has bound it.
#include "Autotest.h"

#include <memory>

#include <spdlog/spdlog.h>

#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>
#include <ship/window/gui/Gui.h>

#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Network/Archipelia/Archipelago/ApClient.h"
#include "soh/Network/Archipelia/Archipelago/ApFileSelect.h"
#include "soh/Network/Archipelia/Archipelago/ApSave.h"
#include "soh/SaveManager.h"
#include "soh/SohGui/SohModals.h"
#include "soh/cvar_prefixes.h"

extern "C" {
#include <z64.h>
#include "functions.h"
#include "variables.h"
#include "src/overlays/gamestates/ovl_file_choose/file_choose.h"
}

namespace Archipelia::Autotest {

namespace {

constexpr int kGapFrames = 4;       // frames between two presses
constexpr int kStuckFrames = 400;   // frames in one menu state before the run gives up (20 s)
constexpr int kMaxQuestPresses = 8; // quests to cycle through at most
constexpr int kBindWaitFrames = 200;

int sSlotIndex = 0;
int sFrames = 0;
int sNextPressFrame = 0;
int sStateSince = 0;
int sQuestPresses = 0;
int sPresses = 0;
int sLoadedFrames = -1; // frames since the save was loaded, -1 before
std::string sLastState;
bool sPrepared = false;
bool sNameStarted = false; // START was pressed in the name entry
bool sCreated = false;     // the game made the file
bool sLoading = false;     // the confirm screen was answered
bool sBoundChecked = false;
bool sFailed = false;
std::string sError;
std::string sQuestName;
Json sStages = Json::array();

void Fail(const std::string& message) {
    if (!sFailed) {
        sFailed = true;
        sError = message;
        SPDLOG_ERROR("[Archipelia] autotest: file select (human): {}", message);
    }
}

void Stage(const char* name) {
    sStages.push_back(name);
    SPDLOG_INFO("[Archipelia] autotest: file select (human): {}", name);
}

SaveFileMetaInfo& Meta(int index) {
    return SaveManager::Instance->fileMetaInfo[index];
}

const char* QuestName(int quest) {
    static const char* const kNames[] = { "normal", "master", "randomizer", "bossrush", "speedrun", "speedrun-master" };
    return quest >= 0 && quest < 6 ? kNames[quest] : "unknown";
}

// The modal "Got it, just let me play!" does: the dismiss callback (HasSeenPresetModal) and closing the popup.
void DismissPresetModal() {
    const auto gui = Ship::Context::GetRawInstance()->GetWindow()->GetGui();
    if (gui == nullptr) {
        return;
    }
    const std::shared_ptr<SohModalWindow> modal =
        std::static_pointer_cast<SohModalWindow>(gui->GetGuiWindow("Modal Window"));
    if (modal != nullptr && modal->IsPopupOpen("Take a look at our presets!")) {
        CVarSetInteger(CVAR_GENERAL("HasSeenPresetModal"), 1);
        modal->DismissPopup();
        SPDLOG_INFO("[Archipelia] autotest: file select (human): preset modal dismissed");
    }
}

// One controller 0 press for this frame. dy < 0 is stick down, dx > 0 stick right (the sign File Select reads).
void Press(FileChooseContext* fc, u16 buttons, s8 dx, s8 dy, const char* what) {
    Input* input = &fc->state.input[0];
    input->press.button |= buttons;
    if (dx != 0) {
        input->rel.stick_x = dx;
    }
    if (dy != 0) {
        input->rel.stick_y = dy;
    }
    sPresses++;
    sNextPressFrame = sFrames + kGapFrames;
    SPDLOG_INFO("[Archipelia] autotest: file select (human): press {} (menuMode {}, configMode {}, selectMode {})", what,
                static_cast<int>(fc->menuMode), static_cast<int>(fc->configMode), static_cast<int>(fc->selectMode));
}

// The target file exists after name entry: a Randomizer file, made by the game itself.
void CheckCreated() {
    if (sCreated || !Meta(sSlotIndex).valid) {
        return;
    }
    sQuestName = QuestName(Meta(sSlotIndex).quest);
    if (Meta(sSlotIndex).quest != QUEST_RANDOMIZER) {
        Fail("the file made in slot " + std::to_string(sSlotIndex + 1) + " is a " + sQuestName +
             " file, not a Randomizer file");
        return;
    }
    sCreated = true;
    Stage("fileCreated");
}

void Drive(FileChooseContext* fc) {
    if (fc->menuMode == FS_MENU_MODE_SELECT) {
        if (fc->selectMode == SM_CONFIRM_FILE) {
            if (fc->confirmButtonIndex != FS_BTN_CONFIRM_YES) {
                Press(fc, 0, 0, -60, "stick down (to Yes)");
            } else {
                Press(fc, BTN_A, 0, 0, "A (confirm Yes)");
                sLoading = true;
                Stage("confirmYes");
            }
        }
        return;
    }
    if (fc->menuMode != FS_MENU_MODE_CONFIG) {
        return;
    }
    switch (fc->configMode) {
        case CM_MAIN_MENU:
            if (fc->buttonIndex < sSlotIndex) {
                Press(fc, 0, 0, -60, "stick down (to the file)");
            } else if (fc->buttonIndex > sSlotIndex) {
                Press(fc, 0, 0, 60, "stick up (to the file)");
            } else {
                Press(fc, BTN_A, 0, 0, sCreated ? "A (open the new file)" : "A (empty file)");
                if (!sCreated) {
                    Stage("emptyFileSelected");
                }
            }
            break;
        case CM_QUEST_MENU:
            if (fc->questType[sSlotIndex] == QUEST_RANDOMIZER) {
                Press(fc, BTN_A, 0, 0, "A (Randomizer quest)");
                Stage("randomizerQuest");
            } else if (++sQuestPresses > kMaxQuestPresses) {
                Fail("the Randomizer quest did not show on the quest menu after " + std::to_string(kMaxQuestPresses) +
                     " presses (hidden by a File Select option?)");
            } else {
                Press(fc, 0, 60, 0, "stick right (next quest)");
            }
            break;
        case CM_SETTINGS_MENU:
            if (fc->randomizerIndex != 0) { // RSM_START_RANDOMIZER
                Press(fc, 0, 0, 60, "stick up (to Start Randomizer)");
            } else if (!ApFileSelect::PendingSeedIsActive()) {
                Fail("the prepared AP seed is no longer in the randomizer context at Start Randomizer");
            } else {
                Press(fc, BTN_A, 0, 0, "A (Start Randomizer)");
                Stage("startRandomizer");
            }
            break;
        case CM_NAME_ENTRY:
            DismissPresetModal();
            if (!sNameStarted) {
                if (fc->newFileNameCharCount <= 0) {
                    Fail("the name entry has no name (the default name \"Link\" was not set)");
                    return;
                }
                Press(fc, BTN_START, 0, 0, "START (cursor to END)");
                sNameStarted = true;
            } else if (fc->kbdY == 5 && fc->kbdButton == FS_KBD_BTN_END) {
                Press(fc, BTN_A, 0, 0, "A (END, name Link)");
                Stage("nameConfirmed");
            }
            break;
        default:
            break; // a rotation, fade or other animation: wait
    }
}

void OnFileChooseMain(void* gameState) {
    FileChooseContext* fc = static_cast<FileChooseContext*>(gameState);
    sFrames++;
    if (sFailed || sLoading) {
        return;
    }
    const ApClient& client = ApClient::GetInstance();
    if (!sPrepared) {
        if (!client.IsSnapshotReady()) {
            return;
        }
        // The seed is built by itself (ApAutoSeed, on File Select): take it when it is there, build only if not
        std::string error;
        if (!ApFileSelect::PendingSeedIsActive() && !ApSeedBuilder::Build(client.GetSnapshot(), &error)) {
            Fail("Prepare seed failed: " + (error.empty() ? std::string("unknown reason") : error));
            return;
        }
        if (Meta(sSlotIndex).valid) {
            Fail("file " + std::to_string(sSlotIndex + 1) + " is not empty; the human path needs an empty file");
            return;
        }
        sPrepared = true;
        sNextPressFrame = sFrames + kGapFrames;
        Stage("seedPrepared");
        return;
    }
    CheckCreated();
    if (sFailed) {
        return;
    }
    // stuck: the same menu state for too long (a press that did nothing, a seed that is not accepted)
    const std::string state = std::to_string(fc->menuMode) + "/" + std::to_string(fc->configMode) + "/" +
                              std::to_string(fc->selectMode) + "/" + std::to_string(fc->buttonIndex);
    if (state != sLastState) {
        sLastState = state;
        sStateSince = sFrames;
    } else if (sFrames - sStateSince > kStuckFrames) {
        Fail("File Select did not move on from menuMode/configMode/selectMode/buttonIndex " + state + " for " +
             std::to_string(kStuckFrames) + " frames");
        return;
    }
    if (sFrames >= sNextPressFrame) {
        Drive(fc);
    }
}

} // namespace

void InstallHumanFileSelect(int saveSlot) {
    sSlotIndex = saveSlot - 1;
    GameInteractor::Instance->RegisterGameHook<GameInteractor::OnFileChooseMain>(OnFileChooseMain);
}

bool HumanFileCreated() {
    return sCreated;
}

const std::string& HumanFileError() {
    return sError;
}

// After the load: the game bound the file to the AP seed (ApSave), or the run fails.
void TickHumanFileSelect() {
    if (!sLoading || sBoundChecked || sFailed || !GameInteractor::IsSaveLoaded()) {
        return;
    }
    if (ApSave::IsBound()) {
        sBoundChecked = true;
        Stage("bound");
    } else if (++sLoadedFrames > kBindWaitFrames) {
        Fail("the file made through File Select is not a bound AP randomizer file (ApSave did not bind it)");
    }
}

Json HumanFileSelectResult() {
    Json result = Json::object();
    result["fileCreated"] = sCreated;
    result["questType"] = sQuestName.empty() ? Json(nullptr) : Json(sQuestName);
    result["fileSelectStages"] = sStages;
    result["fileSelectPresses"] = sPresses;
    result["apBound"] = sBoundChecked;
    return result;
}

} // namespace Archipelia::Autotest
