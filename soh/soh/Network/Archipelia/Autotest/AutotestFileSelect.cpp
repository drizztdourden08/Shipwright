// Archipelia autotest: new Randomizer file from the AP seed, then into gameplay (AUTOTEST.md, flow step 3).
//
// The direct path ("fileSelect": "direct", the default); AutotestFileSelectHuman.cpp is the one that only presses
// buttons. A human creates the file through four screens (quest menu, randomizer menu, preset modal, name entry); this
// file performs the exact calls those screens end in, on the live FileChooseContext, from the OnFileChooseMain hook (it runs at the top of FileChoose_Main, before
// the menu update functions):
//
//   1. ApSeedBuilder::Build(snapshot)       what the automatic build (ApAutoSeed) does, unless it already ran; sets SetSpoilerLoaded(true). It runs
//                                           in the same frame as step 3, because FileChoose_UpdateRandomizer (main
//                                           menu) clears the spoiler flag when no spoiler file exists. A human gets
//                                           the same result over several frames from ApFileSelect.cpp.
//   2. Save_DeleteFile(slot) if occupied    the Erase menu (overwrite the slot)
//      playerName = "Link"                  FileChoose_UpdateMainMenu on an empty slot (default name option)
//      questType[slot] = QUEST_RANDOMIZER   FileChoose_UpdateQuestMenu, and gSaveContext.ship.quest.id like it
//   3. gSaveContext.fileNum = slot;         name entry "END" (z_file_nameset_PAL.c / _NES.c): Sram_InitSave takes the
//      Sram_InitSave(fileChooseCtx)         spoiler path -> Randomizer_InitSaveFile, then Save_SaveFile + wait
//   4. menuMode = FS_MENU_MODE_SELECT,      the confirm screen's "Yes" ends in SM_FADE_OUT -> SM_LOAD_GAME. Setting
//      selectMode = SM_LOAD_GAME            the select mode directly lets FileChoose_Main call the real
//                                           FileChoose_LoadGame later in this same frame: Sram_OpenSave,
//                                           SET_NEXT_GAMESTATE(Play_Init), GameInteractor_ExecuteOnLoadGame, where
//                                           ApSave binds the file exactly as for a human.
//
// Preconditions handled elsewhere: Autotest.cpp sets BootSequence = File Select (title skip) and DebugEnabled = 0, so
// Sram_InitSave and FileChoose_LoadGame never take the debug save / map select branch for file 1.
#include "Autotest.h"

#include <cstring>

#include <spdlog/spdlog.h>

#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/randomizer/SeedContext.h"
#include "soh/Network/Archipelia/Archipelago/ApClient.h"
#include "soh/Network/Archipelia/Archipelago/ApFileSelect.h"
#include "soh/ResourceManagerHelpers.h"
#include "soh/SaveManager.h"

extern "C" {
#include <z64.h>
#include "functions.h"
#include "variables.h"
#include "src/overlays/gamestates/ovl_file_choose/file_choose.h"
}

namespace Archipelia::Autotest {

namespace {

int sSlotIndex = 0; // 0..2

// Save_GetSaveMetaInfo is declared for C only; this is what it returns.
SaveFileMetaInfo& Meta(int index) {
    return SaveManager::Instance->fileMetaInfo[index];
}

bool sCreated = false;
bool sFailed = false;
std::string sError;

// The default "Link" name of FileChoose_UpdateMainMenu, per character set.
void SetDefaultName(int index) {
    static const u8 kLinkPal[] = { 0x15, 0x2C, 0x31, 0x2E, 0x3E, 0x3E, 0x3E, 0x3E };
    static const u8 kLinkNes[] = { 0xB6, 0xCD, 0xD2, 0xCF, 0xDF, 0xDF, 0xDF, 0xDF };
    static const u8 kLinkJpn[] = { 0x81, 0x87, 0x61, 0xDF, 0xDF, 0xDF, 0xDF, 0xDF };
    const u8* name = kLinkNes;
    if (gSaveContext.language == LANGUAGE_JPN) {
        name = kLinkJpn;
    } else if (ResourceMgr_GetGameRegion(0) == GAME_REGION_PAL) {
        name = kLinkPal;
    }
    std::memcpy(Meta(index).playerName, name, 8);
}

void Fail(const std::string& message) {
    sFailed = true;
    sError = message;
    SPDLOG_ERROR("[Archipelia] autotest: {}", message);
}

void OnFileChooseMain(void* gameState) {
    if (sCreated || sFailed) {
        return;
    }
    FileChooseContext* fileChoose = static_cast<FileChooseContext*>(gameState);
    // Only from the idle main menu: fade-in done, no submenu (copy, erase, options, quest) open.
    if (fileChoose->menuMode != FS_MENU_MODE_CONFIG || fileChoose->configMode != CM_MAIN_MENU) {
        return;
    }
    const ApClient& client = ApClient::GetInstance();
    if (!client.IsSnapshotReady()) {
        return;
    }

    // 1. Seed: the automatic build (ApAutoSeed) may have made it already; then it is used as it is (no second build)
    //    and the "seed generated" flag is set, which is what Sram_InitSave needs.
    if (ApFileSelect::PendingSeedIsActive()) {
        Rando::Context::GetInstance()->SetSeedGenerated(true);
    } else {
        std::string error;
        if (!ApSeedBuilder::Build(client.GetSnapshot(), &error)) {
            Fail("seed build failed: " + (error.empty() ? std::string("unknown reason") : error));
            return;
        }
    }

    // 2. Slot: erase, default name, Randomizer quest
    const int index = sSlotIndex;
    if (Meta(index).valid) {
        SPDLOG_INFO("[Archipelia] autotest: erasing file {}", index + 1);
        SaveManager::Instance->DeleteZeldaFile(index); // what Save_DeleteFile (the Erase menu) calls
    }
    SetDefaultName(index);
    fileChoose->buttonIndex = index;
    fileChoose->questType[index] = QUEST_RANDOMIZER;
    gSaveContext.ship.quest.id = QUEST_RANDOMIZER;

    // 3. Name entry END
    gSaveContext.fileNum = index;
    const u16 dayTime = gSaveContext.dayTime;
    Sram_InitSave(fileChoose);
    gSaveContext.dayTime = dayTime;
    if (!Meta(index).valid || Meta(index).quest != QUEST_RANDOMIZER) {
        Fail("Sram_InitSave did not create a Randomizer file in slot " + std::to_string(index + 1));
        return;
    }

    // 4. Confirm "Yes" -> FileChoose_LoadGame runs from FileChoose_SelectModeUpdate later in this frame
    fileChoose->selectedFileIndex = index;
    fileChoose->menuMode = FS_MENU_MODE_SELECT;
    fileChoose->selectMode = SM_LOAD_GAME;
    sCreated = true;
    SPDLOG_INFO("[Archipelia] autotest: Randomizer file {} created, loading", index + 1);
}

} // namespace

namespace {
bool sHuman = false;
} // namespace

void InstallFileSelect(int saveSlot, bool human) {
    sHuman = human;
    if (human) {
        InstallHumanFileSelect(saveSlot);
        return;
    }
    sSlotIndex = saveSlot - 1;
    GameInteractor::Instance->RegisterGameHook<GameInteractor::OnFileChooseMain>(OnFileChooseMain);
}

bool FileCreated() {
    return sHuman ? HumanFileCreated() : sCreated;
}

const std::string& FileError() {
    return sHuman ? HumanFileError() : sError;
}

void TickFileSelect() {
    if (sHuman) {
        TickHumanFileSelect();
    }
}

Json FileSelectResult() {
    if (sHuman) {
        Json result = HumanFileSelectResult();
        result["fileSelectPath"] = "human";
        return result;
    }
    Json result = Json::object();
    result["fileSelectPath"] = "direct";
    result["fileCreated"] = sCreated;
    result["questType"] = sCreated ? Json("randomizer") : Json(nullptr);
    return result;
}

} // namespace Archipelia::Autotest
