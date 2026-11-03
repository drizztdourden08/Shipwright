# Footprint of the community Archipelago port outside `soh/soh/Network/Archipelago/` (input to board item I-8)

Source: `git diff --stat b8a3998c5 community/Harkipellago` (merge-base of `9.3.1` and `community/Harkipellago`, 2026-05-29). Numbers `c+N/-M` are the community lines added/removed against the merge-base. **Drift** is how much upstream changed the same file between the merge-base and 9.3.1 (added + removed lines): **L** under 60, **M** 60 to 300, **H** over 300, **GONE** the file or path does not exist in 9.3.1. H and GONE files cannot be taken as a patch: re-apply by hand against the 9.3.1 version.

## Totals

| Group | Files |
| --- | --- |
| Whole diff | 190 |
| Inside `soh/soh/Network/Archipelago/` (client, console, hint, settings, trie, types, README) | 12 |
| **Outside the folder** | **178** |
| of which assets (models, textures, Blender sources, `soh_assets.h`) | 97 |
| of which build/CI/submodule | 8 |
| of which **C/C++ source and headers that touch the game** | **73** |

Read: the port touches **73 source files** plus 8 build files plus 97 asset files outside the Archipelago folder. Of the 73, 17 sit in the high-drift class (hand re-apply), one is absent in 9.3.1 (`hook_handlers.h`) and one already exists there (`AlwaysOnFixes.cpp`); see "Traps".

## Traps found while checking against 9.3.1

1. `BUILD_REMOTE_CONTROL` / `ENABLE_REMOTE_CONTROL` no longer exist in 9.3.1 (commit `f3413bfd2`). Port the CMake block and the `#ifdef`s as unconditional (details in TRANSPORT.md).
2. `soh/soh/Enhancements/randomizer/hook_handlers.h` (new file in the community branch, 6 lines declaring `RandomizerReturnCurrentlyQueuedItem`) has no counterpart in 9.3.1, and `ItemMessages.cpp` / `hook_handlers.cpp` include it. Declare the function in an existing header instead, or re-add the header.
3. `soh/soh/Enhancements/AlwaysOnFixes.cpp` is a **new file** on the community branch (moves the Outside-ToT `camId == -1` fix out of `UnrestrictedItems.cpp` and `CrowdControl.cpp`), but 9.3.1 **already has** an `AlwaysOnFixes.cpp` containing that fix (l.37-41). Skip the community copy of the file and of the two deletions.
4. `soh/soh/Enhancements/randomizer/randomizer.cpp`: upstream removed about 2800 lines since the merge-base (code moved elsewhere). The community hunks (`IdentifyShopItem`, `Randomizer_Item_Give`, triforce autosave) have to be re-found.
5. `soh/src/overlays/gamestates/ovl_file_choose/*` and `FileSelectEnhancements.*`: 9.3.1 added quest-visibility logic (`SohFileSelect_IsQuestHidden`, `SohFileSelect_CountVisibleQuests`). The community quest-select edit (4th quest slot, `questType[4]`, `CM_*_ARCHIPELAGO_*` config modes, ~490 lines in `z_file_choose.c`) will not apply cleanly; the Archipelago menu has to be rebuilt on top of the new quest-menu code.
6. Some community hunks are not Archipelago features but upstream drift or unrelated fixes (the branch merged `develop`): `HasSeenPresetModal` CVar rename and a text-wrap tweak in `FileSelectEnhancements.cpp`, the special-character table in `CustomMessageManager.cpp`, the Sheik hint and `IdentifyShopItem` rewrite, the bean-salesman tracker tweak, the triforce-win autosave, the missing newline in `z_draw.c`. Check each against 9.3.1 before porting; most are probably already there or obsolete.
7. `Archipelago_InitSaveFile` (called from `z_sram.c`) and `slotMatch`, `GetApItemHint`, `GetApLocationHint`, `IsConnected` (called from OTRGlobals, merchant/static hints, hint.cpp, Anchor menu) live in the Archipelago folder; the outside files are the callers.

## Build, CI, submodules

| File | Change | Drift |
| --- | --- | --- |
| `CMakeLists.txt` | l.90: vcpkg list gains `openssl valijson` | M |
| `soh/CMakeLists.txt` | `FetchContent` for valijson/asio/websocketpp/wswrap/apclientpp, `ASIO_STANDALONE`, OpenSSL + cacert, `/Zc:__cplusplus`, OpenSSL link on Windows and non-Windows (c+95/-3) | M |
| `.gitmodules` | adds `subprojects/wswrap`, `subprojects/apclientpp` (unused by CMake) | L |
| `subprojects/apclientpp`, `subprojects/wswrap` | gitlinks | GONE (new) |
| `.github/workflows/generate-builds.yml` | valijson install step, websocketpp sed patch (c+22) | M |
| `.github/workflows/apt-deps.txt`, `macports-deps.txt` | add `libwebsocketpp-dev`; `openssl`, `websocketpp` | GONE (moved to `linux-build-deps/*.txt`, `.github/macports.yml`) |

## Core headers and save format

| File | Change | Drift |
| --- | --- | --- |
| `soh/include/z64save.h` | `SECTION_ID_ARCHIPELAGO`, `ArchipelagoLocationData`, `ShipArchipelagoSaveContextData` (uri, slot, room hash, password, `locations[RC_MAX]`), union becomes struct, `QUEST_ARCHIPELAGO`, `IS_ARCHIPELAGO` | M |
| `soh/include/z64.h` | `FileChooseContext`: `questType[4]`, `archipelagoIndex/UIAlpha/ArrowOffset` | L |
| `soh/include/functions.h` | declares `Interface_DrawTextLineOverlay` | M |
| `soh/soh/util.h` | `FILE_TYPE_SAVE_ARCHI` | L |

## Save manager

| File | Change | Drift |
| --- | --- | --- |
| `soh/soh/SaveManager.cpp` | `archipelagoData` section id, `archiSave/archiUri/slotName/archiRoomSeed` file meta (init, read, write, copy, delete), `fileType` archi load/save | H |
| `soh/soh/SaveManager.h` | `SaveFileMetaInfo`: `archiSave`, `archiRoomSeed[100]`, `slotName[17]`, `archiUri[50]` | L |

## Game hooks (GameInteractor)

| File | Change | Drift |
| --- | --- | --- |
| `.../game-interactor/GameInteractor_HookTable.h` | new hooks `PostLoadGame`, `OnPlayerDeath`, `OnDialogClose`, `OnRandomizerItemGivenHooks`, `OnArchipelagoItemReceived`, `OnRandomizerExternalCheck` | L |
| `.../GameInteractor_Hooks.h` / `.cpp` | the matching `GameInteractor_Execute*` functions | L |
| `.../vanilla-behavior/GIVanillaBehavior.h` | doc comment: file-select VB hooks now also pass `s16 fileIndex` | H |
| `soh/src/code/z_message_PAL.c` | calls `GameInteractor_ExecuteOnDialogClose()` in `Message_Update` | H |
| `soh/src/overlays/actors/ovl_player_actor/z_player.c` | calls `GameInteractor_ExecuteOnPlayerDeath()` | H |

(`PostLoadGame` is fired from `z_file_choose.c` `FileChoose_LoadGame`, see below.)

## Randomizer core

| File | Change | Drift |
| --- | --- | --- |
| `randomizer/SeedContext.cpp` | +617: `AddReceivedArchipelagoItem`, `GetArchipelagoGIEntry`, `ParseArchipelago`, `...Options`, `...Tricks`, `...ExcludedLocations`, `...ItemsLocations`, `...Hints` (builds the seed from slot data, bypassing logic) | M |
| `randomizer/SeedContext.h` | declares them, `mAPreceiveQueue`, includes `Archipelago.h` | L |
| `randomizer/hook_handlers.cpp` | `ArchipelagoOnReceiveItem`, `RandomizerOnExternalCheckHandler` (sets flags for externally received checks, special cases for Ocarina/Iron Boots/Master Sword/Forest bow), `RC_ARCHIPELAGO_RECEIVED_ITEM` branch in item give, `OnRandomizerItemGivenHooks` call, suppress AP overhead-item notification, `RandomizerReturnCurrentlyQueuedItem`, `ShipInit::Init("IS_ARCHIPELAGO")` + `COND_HOOK`s | H |
| `randomizer/hook_handlers.h` | new 6-line header | GONE (new) |
| `randomizer/randomizer.cpp` | `IdentifyShopItem` guard for `RG_NONE`, `Randomizer_Item_Give` returns early for AP items, triforce win autosave | H |
| `randomizer/item_list.cpp` | three `RG_ARCHIPELAGO_ITEM_*` table entries with custom draw | H |
| `randomizer/item_location.cpp` | `SetCheckStatus` ignores `RC_ARCHIPELAGO_RECEIVED_ITEM` | L |
| `randomizer/draw.cpp` / `draw.h` | `Randomizer_DrawArchipelagoItem` (useful/junk/progression models) | H / L |
| `randomizer/dungeon.cpp` / `.h` | `Dungeons::ResetAllDungeons` | M / M |
| `randomizer/trial.cpp` / `.h` | `Trials::RemoveAllTrials` | L / L |
| `randomizer/settings.cpp` / `.h` | `Settings::ResetExcludedLocations`, includes the AP console window | H / L |
| `randomizer/option.cpp` / `.h` | `Option::GetOptionDefault` | M / M |
| `randomizer/hint.cpp` | foreign-location and AP-item text via `GetApLocationHint` / `GetApItemHint` | M |
| `randomizer/static_data.cpp` | `RA_ARCHIPELAGO_FOREIGN` in `areaNames` | H |
| `randomizer/tricks.cpp` | `RA_ARCHIPELAGO_FOREIGN` area name | L |
| `randomizer/randomizer_check_tracker.cpp` / `.h` | `GetStartingShopItem`, bean-salesman filter tweak | H / L |
| `randomizer/randomizerEnums/RandomizerCheck.h` | `RC_ARCHIPELAGO_RECEIVED_ITEM` | H |
| `.../RandomizerGet.h` | `RG_ARCHIPELAGO_ITEM_USEFUL/JUNK/PROGRESSION` | L |
| `.../RandomizerHintTextKey.h` | `RHT_ARCHIPELAGO_ITEM_*`, `RHT_ARCHIPELAGO_FOREIGN` | M |
| `.../RandomizerMiscEnums.h` | `RA_ARCHIPELAGO_FOREIGN` | L |
| `.../RandomizerOptions.h` | `RO_HINT_DIST_ARCHIPELAGO` | M |

## 3drando hints and messages

| File | Change | Drift |
| --- | --- | --- |
| `3drando/hints.cpp` / `hints.hpp` | Archipelago hint distribution, `CreateHint` and `CreateStoneHints` skip logic (`IsArchipelagoParsing`), `CreateStoneHints` exported | H / L |
| `3drando/hint_list.cpp` | `RHT_ARCHIPELAGO_FOREIGN` text | M |
| `3drando/hint_list/hint_list_item.cpp` | junk/useful/progression AP item hint texts | M |
| `3drando/fill.cpp` | `NotBarren[RA_ARCHIPELAGO_FOREIGN]` | H |
| `Messages/ItemMessages.cpp` | `BuildArchipelagoItemMessage` ("You found X for Player") | M |
| `Messages/MerchantMessages.cpp` | AP item name in shop messages | M |
| `Messages/StaticHints.cpp` | AP item names for Skulltula/100-skulls messages, Sheik OoT hint condition | M |

## Enhancements, cheats, cosmetics, TTS

| File | Change | Drift |
| --- | --- | --- |
| `Enhancements/bootcommands.c` | clear AP connection-status CVars on boot | L |
| `Enhancements/ExtraTraps.cpp` | random ice-trap roll when `IS_ARCHIPELAGO` | M |
| `Enhancements/AlwaysOnFixes.cpp` | new file: ToT camera fix (already in 9.3.1, skip) | M (exists) |
| `Enhancements/Cheats/UnrestrictedItems.cpp` | removes the camId hook (moved to AlwaysOnFixes) | L |
| `Network/CrowdControl/CrowdControl.cpp` | removes the same hook | M |
| `Enhancements/cosmetics/FileSelectMoreInfo.cpp` | hide more-info for archi saves (`s16 fileIndex` in VB hooks) | L |
| `Enhancements/custom-message/CustomMessageManager.cpp` | font special characters (`¥`, overline) | M |
| `Enhancements/custom-message/CustomMessageTypes.h` | extra shop/scrub/Saria text ids | L |
| `Enhancements/tts/tts.cpp` | renamed `SohFileSelect_GetSettingText` to `..GetRandomizerSettingText` | L |

## File select and menus

| File | Change | Drift |
| --- | --- | --- |
| `Enhancements/FileSelectEnhancements.cpp` / `.h` | `ArchipelagoSettingsMenuText`, `ASM_*` enum, `SohFileSelect_GetArchipelagoSettingText`, rename of the randomizer text getter (c+87/-6, c+19) | L / L |
| `src/overlays/gamestates/ovl_file_choose/z_file_choose.c` | Archipelago menu: `FileChoose_RotateToArchipelago`, `UpdateArchipelagoMenu`, `StartArchipelagoMenu`, config modes, file-info drawing for archi saves, `PostLoadGame`, `questType[4]` (c+494/-77) | H |
| `.../file_choose.h` | `CM_ROTATE_TO_ARCHIPELAGO_MENU`, `CM_ARCHIPELAGO_SETTINGS_MENU`, `CM_START_ARCHIPELAGO_SETTINGS_MENU`, `CM_ARCHIPELAGO_SETTINGS_TO_QUEST`, `CM_NAME_ENTRY_TO_ARCHIPELAGO_SETTINGS_MENU` | M |
| `.../z_file_nameset_NES.c`, `z_file_nameset_PAL.c` | name entry returns to the AP menu | M / M |
| `soh/src/code/z_sram.c` | `Sram_InitSave`: quest becomes `QUEST_ARCHIPELAGO` when connected, calls `Archipelago_InitSaveFile` | L |

## In-game HUD, UI, notifications, OTR glue

| File | Change | Drift |
| --- | --- | --- |
| `src/code/z_parameter.c` | status string overlay (`Interface_DrawArchipelagoStatusString`), overlay text drawing functions, call in `Interface_Draw` | H |
| `src/code/z_draw.c` | whitespace only (newline at EOF) | L |
| `soh/Notification/Notification.cpp` | queue/flicker rewrite, 32 px icons, per-item child windows (AP-motivated, not AP-specific) | L |
| `soh/OTRGlobals.cpp` / `.h` | `ParseArchipelago`, `checkArchipelagoSlotInfo`, `Archipelago_ShowArchipelagoMenu` externs | H / M |
| `soh/SohGui/SohGui.cpp` / `.hpp` | three AP ImGui windows (settings, console, hints), `ShowArchipelagoSettingsMenu` | M / L |
| `soh/SohGui/SohMenuNetwork.cpp` | "Archipelago" sidebar entry with three window buttons | L |
| `soh/cvar_prefixes.h` | `CVAR_REMOTE_ARCHIPELAGO` | L |
| `soh/Network/Anchor/Menu.cpp` | disables "Sync Items & Flags" while AP is connected | L |

## Assets (97, not counted in the 73)

- `soh/assets/custom/objects/object_archipelago_item/` (87 files: three display lists `gArchipelagoItemDL`, `gArchipelagoJunkDL`, `gArchipelagoProgressiveDL`, their vertices, triangles and materials, `model.xml`).
- `soh/assets/custom/textures/parameter_static/` (4 PNGs: Junk, Outline, Progressive, Useful), `title_static/gFileSelArchiButtonTex.ia16.png`, `object_mag/gTitleArchipelagoSubtitleTex.rgba32.png`.
- `soh/assets/soh_assets.h` (+20 lines declaring the `gArchipelago*` names), `soh/assets/sources/archipelago/*.blend` (3 Blender sources, about 10 MB).
- The `soh/assets/custom/...` layout and `soh_assets.h` macro style still exist in 9.3.1, so these copy over unchanged.
