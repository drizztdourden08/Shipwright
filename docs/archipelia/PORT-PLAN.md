# Port plan for server mode (board item I-8)

Scope: Archipelago **server mode** in our fork (SoH 9.3.1, branch `archipelia`): connect to an AP room, items in, location checks out, goal, DeathLink, scouting and shop prices, hints, per-save slot binding. Lobby mode, TrapLink/DamageLink, the file-select AP menu and custom AP models are out of scope (deferred, see the batch list).

Inputs: PORT-FOOTPRINT.md (the 73 + 8 + 97 files), TRANSPORT.md (apclientpp + wswrap, FetchContent, `AP_NO_SCHEMA`, OpenSSL, no `BUILD_REMOTE_CONTROL`), LICENSING.md, `community/Harkipellago` (`soh/soh/Network/Archipelago/Archipelago.cpp` is called "the client" below). Every hook and function named here was checked with grep on the `archipelia` tree (= 9.3.1). Nothing was built or run.

**Gate (LICENSING.md risk 2):** the community branch has no licence. Until jeromkiller grants permission, coders implement from this plan and the apclientpp README. They use the client only to check behaviour and must not paste code from it. The AP protocol flow (handlers, `ConnectSlot` flags `0b101`, `_read_hints_<team>_<slot>`, `oot_soh_<key>_<team>_<slot>` data storage) is protocol knowledge and is fine to reuse.

**Prerequisite:** merge branch `worktree-agent-a5c23272863297d7e` (Archipelia tab: `Gui/ArchipeliaMenu.*`, `ArchipeliaService.*`, 2 lines in `SohGui/SohMenu.cpp`) into `archipelia` before batch B1.

## 0. Design in one paragraph

The community branch puts AP into the game through about 70 edits: new hooks, a new quest type, new enums and a new save struct. On 9.3.1 almost all of that can be done from inside `soh/soh/Network/Archipelia/`, for four reasons. (1) 9.3.1 already has hooks for checks (`OnRandoSetCheckStatus`), hints (`OnRandoHintRevealed`), message rewriting (`OnOpenText` filter hooks run after all ID hooks) and save sections (`SaveManager::AddSaveFunction/AddLoadFunction/AddInitFunction`). (2) `Rando::Context`'s public API is enough to build a seed (`GetOption(k).Set`, `GetItemLocation(rc)->SetPlacedItem/SetCustomPrice`, `overrides`, `AddHint`, `Hint(rh, std::vector<CustomMessage>)` = `HINT_TYPE_MESSAGE`, `SetSeed`, `SetSpoilerLoaded`). (3) An AP seed can ride on the normal Randomizer quest. We set `SetSpoilerLoaded(true)`, the player creates a Randomizer file, and `Sram_InitSave` runs `Randomizer_InitSaveFile` unchanged. (4) Anchor (`soh/soh/Network/Anchor/`) already shows how 9.3.1 gives network items (`Packets/GiveItem.cpp`) and applies remote check states (`Packets/SetCheckStatus.cpp`). What remains outside the folder is **3 small source patches** (3 enum values, a 4-line early return, a 4-line accessor) plus the CMake/dependency lines.

Target layout (all new files are picked up by `file(GLOB_RECURSE soh__ "soh/*.cpp" ...)` in `soh/CMakeLists.txt` l.133):

```
soh/soh/Network/Archipelia/
  ArchipeliaService.{h,cpp}        facade (exists); Server mode delegates to Archipelago/ApClient
  Archipelia.cmake                 deps block (included from soh/CMakeLists.txt)
  Archipelago/ApInterfaces.h       frozen cross-batch contract (B1)
  Archipelago/ApClient.{h,cpp}     apclientpp wrapper, handlers, pump (B1)
  Archipelago/ApSeedBuilder.*      slot_data + scouts -> Rando::Context (B2)
  Archipelago/ApItems.*            the 3 foreign-item RGs: table entries, names (B2)
  Archipelago/ApHints.*            foreign/gossip hints as HINT_TYPE_MESSAGE (B2)
  Archipelago/ApSave.*             save section, binding, reconnect (B3)
  Archipelago/ApGameBridge.*       in-game hooks: items, checks, goal, DeathLink, hint triggers, texts (B4)
  Gui/ApServerPanel.*, ApConsoleWindow.*, ApHintWindow.*, ApStatusOverlay.* (B5)
  Options/ApCVars.h                CVar names (B1)
```

## 1. What the client needs from the game, function by function

| Function | Community branch (files / functions) | 9.3.1 way (hook or API; all verified) |
| --- | --- | --- |
| **Pump the socket** | `RegisterArchipelago`: `COND_HOOK(OnGameFrameUpdate, true, Poll)` | Same: `COND_HOOK(OnGameFrameUpdate, true, ...)` in `ApClient.cpp`, registered with `RegisterShipInitFunc` (`soh/soh/ShipInit.hpp`). `OnGameFrameUpdate` also runs on title and file select, so connecting before creating a file works. |
| **Receive item** | `OnItemReceived` -> queue -> `GameInteractor_ExecuteOnArchipelagoItemReceived` (new hook) -> `hook_handlers.cpp ArchipelagoOnReceiveItem` pushes `RC_ARCHIPELAGO_RECEIVED_ITEM` (new RC) into `randomizerQueuedChecks`; `SeedContext::GetArchipelagoGIEntry` | Our own queue in `ApGameBridge.cpp`, on the pattern 9.3.1 already uses twice (`TimeSaverOnPlayerUpdateHandler` in `TimeSavers/timesaver_hook_handlers.cpp` l.1379, the rando queue in `hook_handlers.cpp` l.455). `COND_HOOK(OnPlayerUpdate, bound, ...)`: if the player is free (same state test as l.459-462) **and** `player->getItemId == GI_NONE` (so we never overwrite a rando-queue give in the same frame), call `GiveItemEntryWithoutActor(gPlayState, Rando::StaticData::RetrieveItem(rg).GetGIEntry_Copy())` (`functions.h` l.461). Confirm in `COND_HOOK(OnItemReceive, ...)` by matching modIndex/itemId, then `ApSave::lastReceivedIndex++`. Ice traps: `gSaveContext.ship.pendingIceTrapCount++` (as Anchor `GiveItem.cpp`). CVar option "instant receive": `Randomizer_Item_Give` + `Notification::Emit` exactly like Anchor `HandlePacket_GiveItem`. Name -> RG via `Rando::StaticData::itemNameToEnum`; unobtainable -> `RG_BLUE_RUPEE` (as the client). |
| **Send check on collection** | new hook `OnRandomizerItemGivenHooks` fired from the rando queue | `COND_HOOK(OnRandoSetCheckStatus, bound, (rc, status))`, fired by `ItemLocation::SetCheckStatus` (`item_location.cpp` l.146). Send when `status` is `RCSHOW_COLLECTED` or `RCSHOW_SAVED`; filter on `get_missing_locations()`; name via `Rando::StaticData::GetLocation(rc)->GetName()` -> `apClient->get_location_id`. On (re)connect: resend every `HasObtained()` location (client `SynchSentLocations`). Ignore while applying external checks (guard flag, as Anchor `isResultOfHandling`). |
| **External checks** (location checked elsewhere / `!collect`) | `QueueExternalCheck` -> new hook `OnRandomizerExternalCheck` -> `RandomizerOnExternalCheckHandler` in `hook_handlers.cpp` (sets flags, pushes RC) | In `ApGameBridge.cpp`: `loc->GetCollectionCheck()` (`location.h` l.91), then set the flag with the public C API (`Flags_SetTreasure/Collectible/RandomizerInf/EventChkInf/ItemGetInf/InfTable`). For another scene, write `gSaveContext.sceneFlags[scene]` and call `GameInteractor_ExecuteOnSceneFlagSet(scene, FLAG_SCENE_TREASURE/COLLECTIBLE, flag)` (`GameInteractor_Hooks.h` l.23, same trick as `PlantAllBeans` in `hook_handlers.cpp` l.480). The rando handlers then queue the RC themselves. Keep the client's special cases (OoT, Iron Boots chest, Forest bow chest, Master Sword, 10 Big Poes). Alternative if this misbehaves: mark collected only, as Anchor `HandlePacket_SetCheckStatus` does (`SetCheckStatus` + `CheckTracker::Recalculate*`). |
| **Goal** | `AfterSceneCommands`: `SCENE_CHAMBER_OF_THE_SAGES && cutsceneIndex == 0xFFF2` -> `StatusUpdate(GOAL)` | Keep that test (`COND_HOOK(AfterSceneCommands, ...)` exists). Also send on `OnRandoSetCheckStatus(RC_WINCON, collected)` (9.3.1 win condition / triforce hunt, `hook_handlers.cpp` l.283) and on `COND_ID_HOOK(OnBossDefeat, ACTOR_BOSS_GANON2, ...)` (as Anchor `HookHandlers.cpp`). Idempotent, one send per session. |
| **DeathLink out** | new hook `OnPlayerDeath` patched into `z_player.c func_80836448` | No patch. In `OnGameFrameUpdate`, detect the edge of `gPlayState->gameOverCtx.state` to `GAMEOVER_DEATH_START` (`z_player.c` l.3542 sets it only when no fairy is consumed). Then `Bounce` with tag `DeathLink`, with a 10 s echo window (as the client). |
| **DeathLink in** | bounced handler sets `gSaveContext.health = 0` | Same, from `ApClient` bounced handler -> `ApGameBridge::ApplyDeath()`, only when `GameInteractor::IsSaveLoaded()` and not paused (as the client). |
| **Scouting / shop prices** | `StartLocationScouts` (all missing+checked), `ParseArchipelagoItemsLocations` (`SetPlacedItem`, `SetCustomPrice` from `slot_data["shop_prices"]`, vanilla shop items) | Same AP flow in `ApClient`; placement in `ApSeedBuilder` via the public `ItemLocation` API (`SetPlacedItem`, `SetCustomPrice`) and `ctx->overrides[rc] = ItemOverride(rc, model); SetTrickName(...)` for own ice traps (`SeedContext.h` `overrides` is public). |
| **Hints out (in-game reading -> server hint)** | new hook `OnDialogClose` (patch in `z_message_PAL.c`) + big `textId` switch; `OnShopSlotChange` + `CheckTracker::GetStartingShopItem` (new) | Primary: `COND_HOOK(OnRandoHintRevealed, bound, (rh))` (fired by `ReadHintMessage` in `Messages/StaticHints.cpp` l.33 and `GossipStoneHints.cpp` l.22). Foreign list for `rh` -> `CreateHints(loc, player)`; otherwise `RAND_GET_HINT(rh)->GetHintedLocations()` -> local `CreateHints`. Shops: `COND_HOOK(OnShopSlotChange, ...)` + `OTRGlobals::Instance->gRandomizer->IdentifyShopItem(scene, slot)` (public, `randomizer.h` l.30) for the RC. Leftover textId-only cases (Anju, scrubs, merchants, fishing, HBA): poll `Message_GetState(&gPlayState->msgCtx) == TEXT_STATE_CLOSING` (`functions.h` l.2429, `z64.h` l.620) in `OnGameFrameUpdate` and run the client's switch. |
| **Hints in (server hint list)** | `SetNotify/Get("_read_hints_t_s")`, `UpdateHints`, `ArchipelagoHintWindow` | Same, in `ApClient` + `Gui/ApHintWindow`. No game-side need. |
| **Foreign-location text in static/gossip hints** | `RA_ARCHIPELAGO_FOREIGN` area + `hint.cpp` branch calling `GetApLocationHint`; `RO_HINT_DIST_ARCHIPELAGO` + `IsArchipelagoParsing` patches in `3drando/hints.cpp` | Build these hints as **`HINT_TYPE_MESSAGE`** (`hint.h` ctor `Hint(rh, std::vector<CustomMessage>)`; `hint.cpp` l.287 serves `messages[id]`; the altar builders call `ReadHintMessage`, so they work too). The text is rendered at seed-build time with the client's `GetApLocationHint` clarity rules. Gossip stones: pick from scouted items in `ApHints.cpp` and `AddHint(RH_*_GOSSIP_STONE..., Hint(rh, {msg}))`. Then call `CreateStaticHints()` (`3drando/hints.hpp` l.74), which only fills hints we left disabled. No new RA/RHT/RO enums. |
| **Foreign-item text** ("You found X for Player", shop/merchant/skulltula names) | patches in `ItemMessages.cpp` (`BuildArchipelagoItemMessage` + `RandomizerReturnCurrentlyQueuedItem`), `MerchantMessages.cpp`, `StaticHints.cpp`, `hint.cpp GetItemHintText` | `GameInteractor::Instance->RegisterGameHookForFilter<OnOpenText>(filter, fn)` (`GameInteractor.h` l.409). `GameInteractor_ExecuteOnOpenText` runs global, then ID, then **filter** hooks (`GameInteractor_Hooks.cpp` l.397-400), so our hook runs last and rebuilds the message with `CustomMessage::LoadIntoFont()`. For `TEXT_RANDOMIZER_CUSTOM_ITEM` we need the RC being given: **patch (b)** `Randomizer_GetQueuedCheck()` in `hook_handlers.cpp`. Merchant/skulltula texts: same filter on their text IDs (`Messages/MerchantMessages.cpp` l.205-209, `StaticHints.cpp`). Default item `HintText` = `RHT_MYSTERIOUS_ITEM`. Notification on `OnRandoSetCheckStatus` when the GI animation is skipped (as the client `OnItemGiven`). |
| **AP item models** | 3 RGs, `item_list.cpp` entries, `Randomizer_DrawArchipelagoItem` + 87 asset files | 3 RGs (**patch (b)** `RandomizerGet.h`). Entries filled from our folder at init: `Rando::StaticData::RetrieveItem(rg) = Item(...)` (returns `Item&`, `item_list.cpp` l.531) + `itemNameToEnum[name] = rg` (`static_data.h` l.81), draw func `Randomizer_DrawMysteryItem` (`draw.h` l.32) via `SetCustomDrawFunc`. Give: **patch (b)** early return in `Randomizer_Item_Give` (its `default:` does `assert(false)`, `randomizer.cpp` l.1466). |
| **Save binding** | `z64save.h` `ShipArchipelagoSaveContextData` (+ `locations[RC_MAX]` strings), `QUEST_ARCHIPELAGO`, `IS_ARCHIPELAGO`, `FILE_TYPE_SAVE_ARCHI`, SaveManager meta, `Archipelago_InitSaveFile` from `z_sram.c` | Own struct in `ApSave.cpp`; `SaveManager::Instance->AddInitFunction / AddSaveFunction("archipelia", 1, fn, true, SECTION_PARENT_NONE) / AddLoadFunction("archipelia", 1, fn)` (as `randomizer_check_tracker.cpp` l.2662-2664). The file stays a normal Randomizer save (`FILE_TYPE_SAVE_RANDO`). Bind in `COND_HOOK(OnLoadGame, ...)` (fired after `Sram_OpenSave`, `z_file_choose.c` l.2783) when a pending AP seed exists and the save's rando hash equals it. Store foreign-location data **by AP location name**, not by RC index. Defer the post-load work to the first `OnPlayerUpdate` (Anchor's `justLoadedSave` pattern), so we need no new `PostLoadGame` hook. |
| **New save from a room** | 4th quest in `z_file_choose.c`; `Sram_InitSave` forces `QUEST_ARCHIPELAGO` | No patch: `ApSeedBuilder` sets `SetSpoilerLoaded(true)`. The player picks the existing Randomizer quest and `Sram_InitSave` (`z_sram.c` l.264) takes the spoiler path. The Archipelia tab shows "seed ready, create a Randomizer file". |
| **Disable Anchor item sync while connected** | edit `Anchor/Menu.cpp` + side effect in `IsConnected()` | In `OnGameFrameUpdate` while connected: `CVarSetInteger(CVAR_REMOTE_ANCHOR("RoomSettings.SyncItemsAndFlags"), 0)` (client l.642-645). |
| **GUI windows / status HUD** | `SohGui.cpp` registers 3 windows; `z_parameter.c` draws a status string; `bootcommands.c` clears CVars | `Ship::Context::GetRawInstance()->GetWindow()->GetGui()->AddGuiWindow(...)` from our ShipInit func (`ShipInit::InitAll` runs after `SohGui::SetupGuiElements`, `OTRGlobals.cpp` l.1567/1623; precedent `controls/Mapper.cpp` l.1674). Status overlay as an ImGui window. Status lives in memory, not CVars. |

## 2. The 73 source files outside the folder

(a) replaced by a hook or API used from our folder, (b) minimal patch still needed, (c) not needed for server mode (or already in 9.3.1, or deferred). **H** = one of the 17 heavily-drifted files.

| # | File | Class | Note |
| --- | --- | --- | --- |
| 1 | include/functions.h | c | overlay text -> ImGui |
| 2 | include/z64.h | c | file-select fields, deferred |
| 3 | include/z64save.h | a | own struct + save section |
| 4 | Enhancements/AlwaysOnFixes.cpp | c | already in 9.3.1 |
| 5 | Cheats/UnrestrictedItems.cpp | c | same |
| 6 | ExtraTraps.cpp | c | TrapLink deferred |
| 7-8 | FileSelectEnhancements.cpp/.h | c | AP file-select menu deferred |
| 9 | bootcommands.c | a | status in memory |
| 10 | cosmetics/FileSelectMoreInfo.cpp | c | deferred |
| 11 | custom-message/CustomMessageManager.cpp | c | our `SanitizeName` maps to supported glyphs |
| 12 | custom-message/CustomMessageTypes.h | c | |
| 13-15 | GameInteractor_HookTable.h, _Hooks.cpp, _Hooks.h | a | no new hooks (see section 1) |
| 16 | **H** vanilla-behavior/GIVanillaBehavior.h | c | doc comment for file select |
| 17 | **H** 3drando/fill.cpp | c | no `RA_ARCHIPELAGO_FOREIGN` |
| 18-19 | 3drando/hint_list.cpp, hint_list/hint_list_item.cpp | c | message hints instead |
| 20 | **H** 3drando/hints.cpp | a | message hints + `CreateStaticHints()` |
| 21 | 3drando/hints.hpp | a | `CreateStaticHints` already exported |
| 22 | Messages/ItemMessages.cpp | a | `OnOpenText` filter hook |
| 23 | Messages/MerchantMessages.cpp | a | same |
| 24 | Messages/StaticHints.cpp | a | same + message hints |
| 25-26 | SeedContext.cpp/.h | a | public Context API in `ApSeedBuilder` |
| 27 | **H** draw.cpp | a | `Randomizer_DrawMysteryItem` |
| 28 | draw.h | a | |
| 29-30 | dungeon.cpp/.h | a | `Dungeons::ClearAllMQ` / per-dungeon setters |
| 31 | hint.cpp | a | `HINT_TYPE_MESSAGE` |
| 32 | **H** hook_handlers.cpp | **b** | accessor, below |
| 33 | hook_handlers.h | c | accessor declared `extern` in our folder |
| 34 | **H** item_list.cpp | a | entries filled from our init (fallback: b, 6 lines) |
| 35 | item_location.cpp | c | no fake RC |
| 36-37 | option.cpp/.h | a | `Option::GetMenuOptionDefault` exists (`option.h` l.211) |
| 38 | **H** randomizer.cpp | **b** | `Randomizer_Item_Give` early return; `IdentifyShopItem` guard and triforce autosave not needed |
| 39 | **H** randomizerEnums/RandomizerCheck.h | c | no `RC_ARCHIPELAGO_RECEIVED_ITEM` |
| 40 | randomizerEnums/RandomizerGet.h | **b** | 3 values |
| 41-43 | RandomizerHintTextKey.h, RandomizerMiscEnums.h, RandomizerOptions.h | c | no RHT/RA/RO additions |
| 44 | **H** randomizer_check_tracker.cpp | a | `IdentifyShopItem` instead of `GetStartingShopItem` |
| 45 | randomizer_check_tracker.h | a | |
| 46 | **H** settings.cpp | a | exclusions via `GetItemLocation(rc)->SetExcludedOption(RO_GENERIC_OFF)` |
| 47 | settings.h | a | |
| 48 | **H** static_data.cpp | c | no area name |
| 49-50 | trial.cpp/.h | a | `GetTrials()->GetTrialList()` + `SetAsSkipped/SetAsRequired` |
| 51 | tricks.cpp | c | |
| 52 | tts/tts.cpp | c | rename only |
| 53 | Network/Anchor/Menu.cpp | a | CVar forced off |
| 54 | Network/CrowdControl/CrowdControl.cpp | c | already in 9.3.1 |
| 55 | Notification/Notification.cpp | c | cosmetic rewrite, not AP-specific |
| 56 | **H** OTRGlobals.cpp | c | externs no longer needed |
| 57 | OTRGlobals.h | c | |
| 58 | **H** SaveManager.cpp | a | `AddSaveFunction` etc.; file-select meta deferred |
| 59 | SaveManager.h | a | |
| 60-61 | SohGui/SohGui.cpp/.hpp | a | `AddGuiWindow` from our init |
| 62 | SohGui/SohMenuNetwork.cpp | c | the Archipelia tab replaces it |
| 63 | cvar_prefixes.h | a | `#define CVAR_ARCHIPELIA(v) CVAR_REMOTE("Archipelia." v)` in `Options/ApCVars.h` |
| 64 | util.h | c | no `FILE_TYPE_SAVE_ARCHI` |
| 65 | src/code/z_draw.c | c | whitespace |
| 66 | **H** src/code/z_message_PAL.c | a | `Message_GetState` polling + `OnRandoHintRevealed` |
| 67 | **H** src/code/z_parameter.c | a | ImGui status overlay |
| 68 | src/code/z_sram.c | a | spoiler path + `OnLoadGame` binding |
| 69 | **H** ovl_player_actor/z_player.c | a | `gameOverCtx.state` edge |
| 70 | ovl_file_choose/file_choose.h | c | deferred |
| 71 | **H** ovl_file_choose/z_file_choose.c | c | deferred (needs a rebuild on the 9.3.1 quest-visibility code) |
| 72-73 | z_file_nameset_NES.c / _PAL.c | c | deferred |

Tally: **3 (b)**, 41 (a), 29 (c). Of the 17 H files: 2 patched (`hook_handlers.cpp`, `randomizer.cpp`, both with small hunks in stable places), 9 (a), 6 (c).

The three patches (each with a `// Archipelia` marker comment so rebases find them):

```cpp
// randomizerEnums/RandomizerGet.h, under "// Custom Items", after RANDO_ENUM_ITEM(RG_ROCS_FEATHER):
RANDO_ENUM_ITEM(RG_ARCHIPELAGO_ITEM_PROGRESSION) // Archipelia
RANDO_ENUM_ITEM(RG_ARCHIPELAGO_ITEM_USEFUL)
RANDO_ENUM_ITEM(RG_ARCHIPELAGO_ITEM_JUNK)

// randomizer.cpp, Randomizer_Item_Give, right after `RandomizerGet item = (RandomizerGet)giEntry.getItemId;`
if (item >= RG_ARCHIPELAGO_ITEM_PROGRESSION && item <= RG_ARCHIPELAGO_ITEM_JUNK) { // Archipelia: foreign item
    return Return_Item_Entry(giEntry, RG_NONE);
}

// hook_handlers.cpp, appended at end of file:
extern "C" RandomizerCheck Randomizer_GetQueuedCheck() { // Archipelia: RC of the item being given
    return randomizerQueuedCheck;
}
```

Build lines outside the folder: `soh/CMakeLists.txt` +1 (`include(${CMAKE_CURRENT_SOURCE_DIR}/soh/Network/Archipelia/Archipelia.cmake)` after the `target_link_libraries` block at l.772-774). Root `CMakeLists.txt` l.106: add `openssl` to `vcpkg_install_packages`. Dependency lists: `linux-build-deps/{apt,dnf,pacman,zypper}.txt`, `flake.nix`, `.github/macports.yml`. The existing 2 lines in `SohGui/SohMenu.cpp` (Archipelia tab) stay.

Fallback patches, only if a check in B2/B4 fails: `item_list.cpp` (6 lines) if `InitItemTable` runs again after our init and wipes the entries; `z_message_PAL.c` (1 line, `OnDialogMessage`-style close hook) if polling misses closes.

## 3. The 97 asset files

| Files | What | Server mode? | Recommendation |
| --- | --- | --- | --- |
| `custom/objects/object_archipelago_item/` (87: `gArchipelagoItemDL`, `gArchipelagoJunkDL`, `gArchipelagoProgressiveDL`, vtx/tri/mat, `model.xml`) | 3D AP-logo models for foreign items in chests, freestanding, shops | Nice to have, not required | **Defer.** v1 uses `Randomizer_DrawMysteryItem` (existing SoH custom model) with the item class shown in text and notification. Port later only with written permission (LICENSING risk 2), or have our own model made in Blender. |
| `custom/textures/parameter_static/` (4 PNG: Junk, Outline, Progressive, Useful) | Notification icons | No | Defer; notifications without an icon, or reuse an existing rando icon. |
| `custom/textures/title_static/gFileSelArchiButtonTex.ia16.png` | File-select "Archipelago" button | No (file-select menu deferred) | Defer. If ever needed, draw it ourselves; do not derive it from vanilla button textures. |
| `custom/objects/object_mag/gTitleArchipelagoSubtitleTex.rgba32.png` | Title-screen subtitle | No | Do not port. Provenance is unclear and it sits in a vanilla title object. |
| `soh_assets.h` (+20 lines) | Declarations of the above | No | Not needed while nothing is ported. |
| `sources/archipelago/*.blend` (3, about 10 MB) | Blender sources of the 3 models | No | Do not ship in the repo. Keep outside if the models are ported. |

None of these are needed for server mode, so no ROM-derived data ships. If any are ported later, record their provenance in LICENSING.md first.

## 4. The randomizer seed

**Community flow:** `RequestInitData` fetches `_read_item_name_groups_<game>` and `_read_location_name_groups_<game>` for every game. `InitForeignHints` parses `slot_data["static_hints"]` (`{hintName: [[player, location], ...]}`). `StartLocationScouts` scouts all missing and checked locations. Then `ParseArchipelago()` (OTRGlobals extern -> `Context::ParseArchipelago`):

1. reset: entrances unshuffled, `ResetAllDungeons`, `RemoveAllTrials`, `ResetExcludedLocations`;
2. `SetSeed(slot_data["archipelago_seed"])`, `Random_Init`;
3. `ParseArchipelagoItemsLocations`: all RCs cleared (`RG_NONE`, tokens `RG_GOLD_SKULLTULA_TOKEN`), `AddLocation(rc)` + `SetAsHintable` for each scouted location. Own items are placed by name; own ice traps get a random model override. Foreign items become `RG_ARCHIPELAGO_ITEM_{PROGRESSION|USEFUL|JUNK}` by AP flags (bit0 or bit2 -> progression, bit1 -> useful, else junk). Then `shop_vanilla_items`, then `shop_prices` -> `SetCustomPrice`;
4. `ParseArchipelagoOptions`: all options set to their default, then about 150 explicit `mOptions[RSK_*].Set(slot_data[...])` lines, many with int -> RO mapping; prices forced fixed, entrance shuffle/MQ off, `RSK_HINT_DISTRIBUTION = RO_HINT_DIST_ARCHIPELAGO`;
5. `ParseArchipelagoTricks` (`enable_all_tricks` / `tricks_in_logic` by name), `ParseArchipelagoExcludedLocations` (all off), `ParseArchipelagoHints` (`HintReset`, foreign hints with `RA_ARCHIPELAGO_FOREIGN`, then `CreateStaticHints` + `CreateStoneHints` with logic skipped).

The save is then created through `Sram_InitSave` with `QUEST_ARCHIPELAGO` -> `Randomizer_InitSaveFile` + `Archipelago_InitSaveFile`. There is no spoiler file, and the AP data lives in the save.

**Our flow:** same steps in `ApSeedBuilder::Build(const ApSnapshot&)`, using only public `Rando::Context` API (see section 0). Then `SetSeedGenerated(false); SetSpoilerLoaded(true)` and set `hashIconIndexes` deterministically from the room seed. The snapshot (`slot_data`, scouts, groups, static hints, room seed, slot name) is also kept for binding in B3. Location and item names: on 9.3.1, `itemNameToEnum` keeps every item name of the merge-base (none removed), and `locationNameToEnum` loses only "Completed Triforce" (now `RC_WINCON` "Win Condition"). Still map through a compat table in `ApNames.cpp`, log unknown names, and never index `[RC_UNKNOWN_CHECK]`.

**9.3.1 randomizer API changes that affect the builder** (23 of the RSK/RO names the community uses no longer exist):

| Community (merge-base) | 9.3.1 |
| --- | --- |
| `RSK_LACS_OPTIONS`, `RSK_LACS_{STONE,MEDALLION,REWARD,DUNGEON,TOKEN}_COUNT`, `RO_GANON_BOSS_KEY_LACS_*` | GBK decoupled from LACS (#5838): `RSK_GBK_OPTIONS`, `RSK_GBK_*_COUNT`, `RO_GANON_BOSS_KEY_{STONES,MEDALLIONS,REWARDS,DUNGEONS,TOKENS,TRIFORCE_PIECES}`; resolved trigger via `Context::GBKCondition(RandoOptionCheckTrigger)` (new) |
| `RSK_TRIFORCE_HUNT`, `RSK_TRIFORCE_HUNT_PIECES_REQUIRED` | `RSK_WINCON` = `RO_WINCON_TRIFORCE_PIECES` + `RSK_WINCON_TRIFORCE_COUNT`; `RSK_TRIFORCE_HUNT_PIECES_LOCATION` new; `Context::WinCondition()`; goal check `RC_WINCON` replaces `RC_TRIFORCE_COMPLETED` |
| (none) | `RSK_GANONS_SOUL*` + `RC_GANON_SOUL`, `RC_GANONS_BOSS_KEY` check triggers (`CheckTriggers()`, `hook_handlers.cpp` l.270) |
| `RSK_LOGIC_RULES` + `RO_LOGIC_GLITCHLESS/NO_LOGIC` | `RSK_NO_LOGIC` checkbox (#7196) |
| `RSK_ALL_LOCATIONS_REACHABLE` | `RSK_ALL_CHECKS_REACHABLE` |
| `RSK_SKIP_CHILD_ZELDA` | `RSK_SHUFFLE_ZELDAS_LETTER` / `RSK_STARTING_ZELDAS_LETTER` (#6938) |
| `RSK_SKIP_SCARECROWS_SONG` | `RSK_STARTING_SCARECROWS_SONG` / `RSK_SHUFFLE_SCARECROWS_SONG` (#7205) |
| `RSK_MASK_QUEST` | removed (#7104), masks in starting items (`RSK_STARTING_*_MASK`) |
| `RSK_KAK_GATE` | removed; no replacement key found, check `kakariko_gate` semantics |
| `RO_HINT_DIST_ARCHIPELAGO` | never existed upstream; not needed (message hints) |
| `GetFinalGIEntry(rc, check, ogItemId)` | extra `spoilAreas` parameter |
| `Option::GetOptionDefault` (community helper) | `Option::GetMenuOptionDefault()` |

New 9.3.1 shuffles that the apworld (`oot_soh` 1.4.2, `tools/apworld/apworld.lock.json`) does not know must be **forced off**: rocks (#5015), icicles/red ice (#6462), signs (#6406), wonder items (#6342), beggar (#6455), silver rupees (#5659), treasure chest game (#7020), scarecrow song, Zelda's letter, progressive BGS (#7037), shop gating (#6700), early Granny potion (#6693). Rule for the coder: reset every option to `GetMenuOptionDefault()`, explicitly set every `RSK_SHUFFLE_*` not in the map to off, and fail loudly when a new upstream `RSK_SHUFFLE_*` appears. Client version check: `slot_data["apworld_version"]` major.minor must equal `1.4` (game name "Ship of Harkinian").

## 5. Batches

Interface rule: B1 creates `Archipelago/ApInterfaces.h` with every cross-batch declaration (`ApSnapshot`, `ApClient` public API, `ApSeedBuilder::Build/HasPending/PendingHash`, `ApSave::IsBound/LastReceivedIndex/SetLastReceivedIndex/ForeignInfo(locName)`, `ApGameBridge::OnItemsReceived/OnLocationsChecked/ApplyDeath`, the `extern "C" Randomizer_GetQueuedCheck` declaration). After B1 the file is frozen and only the lead may change it. Each batch owns only the files listed. Order: **B1 -> (B2 and B5 in parallel) -> B3 -> B4** (each later batch links against the earlier ones).

### B1: dependencies, transport, client core
- Owns: `soh/CMakeLists.txt` (+1 line), root `CMakeLists.txt` (vcpkg `openssl`), `linux-build-deps/*.txt`, `flake.nix`, `.github/macports.yml`, `.github/workflows/*` (only if a dependency step is needed), `Archipelia/Archipelia.cmake`, `Archipelia/networking/cacert.pem` (pinned, with its licence note) or `URL_HASH`, `ArchipeliaService.{h,cpp}`, `Archipelago/ApInterfaces.h`, `Archipelago/ApClient.{h,cpp}`, `Options/ApCVars.h`.
- Scope: TRANSPORT.md recommendation 1 (asio 1.30.2, websocketpp `bce2586` via `FetchContent_Declare`+`MakeAvailable` with no CMP0169 warning, wswrap `d0505e0`, apclientpp `7f33a38`, `AP_NO_SCHEMA`, `ASIO_STANDALONE`, OpenSSL static + link, MSVC `/Zc:__cplusplus` on the target, cacert installed to `networking/`). `ApClient`: connect/retry/disconnect, all handlers storing data (slot data, scouts, groups, static hints, hint list, print-json lines into a ring buffer), `ConnectSlot(slot, pw, 0b101, tags, {0,6,7})`, version check, `RequestInitData` -> `snapshotReady`. It does not touch game state yet; it calls the `ApGameBridge` hooks through `ApInterfaces.h` function pointers registered at runtime, so it links alone. Pump in `OnGameFrameUpdate`. `ArchipeliaService::Connect/Disconnect/GetStatus` delegate in Server mode.
- Acceptance: the build passes on Windows (MSVC) and Linux (gcc). With a local `ArchipelagoServer` and an `oot_soh` 1.4.2 multiworld, Connect from a debug call reaches `SLOT_CONNECTED`, logs slot data keys, then reaches "snapshot ready". A wrong password or version gives a clean error and a disconnect. No file outside the owned list is touched.

### B2: seed builder, foreign items, hints, enum and give patches
- Owns: `Archipelago/ApSeedBuilder.{h,cpp}`, `ApItems.{h,cpp}`, `ApHints.{h,cpp}`, `ApNames.{h,cpp}`, `tests/archipelia/fixtures/snapshot-*.json` (recorded from B1), patch `randomizerEnums/RandomizerGet.h`, patch `randomizer.cpp`.
- Scope: section 4. `ApItems` registers the 3 RGs at ShipInit (entries, names, `Randomizer_DrawMysteryItem`, `RHT_MYSTERIOUS_ITEM`, `ITEM_CATEGORY_*` per class) and verifies at file load that the entries survive (assert + log). `ApHints`: foreign static hints and gossip stones as `HINT_TYPE_MESSAGE` (clarity rules of `GetApItemHint` / `GetApLocationHint`), then `CreateStaticHints()`. Debug console command `ap_build_fixture <file>`, so the builder runs without a server.
- Acceptance: from a fixture, the Randomizer quest becomes selectable. A new file starts and its placed items, prices and settings match the fixture (dump via the existing spoiler writer or the check tracker). Gossip, altar and Ganondorf texts render without asserts. No unknown names are logged for a fresh 1.4.2 seed.

### B5: GUI (parallel with B2)
- Owns: `Gui/ArchipeliaMenu.{h,cpp}` (exists), `Gui/ApServerPanel.*`, `Gui/ApConsoleWindow.*`, `Gui/ApHintWindow.*`, `Gui/ApStatusOverlay.*`.
- Scope: server/slot/password fields (CVars from `ApCVars.h`), Connect/Disconnect, status, "seed ready: create a Randomizer file" banner, DeathLink toggle (applies via `ConnectUpdate` tags), console (print-json colours, `Say`), hint window (list, status change via `UpdateHint`, item/location name trie optional), status overlay. Windows registered with `AddGuiWindow` from our ShipInit.
- Acceptance: the tab and windows open and close and persist their CVars. The console shows server chat and accepts `!help`. The hint window lists and updates hints. No change outside the folder.

### B3: save binding and persistence
- Owns: `Archipelago/ApSave.{h,cpp}`.
- Scope: section 1 "Save binding". Struct: bound flag, uri, slot name, room seed, optional password, `lastReceivedIndex`, foreign item info keyed by AP location name (item, player, flags, hint group), foreign hint lists. Registered with `AddInitFunction/AddSaveFunction/AddLoadFunction`. Binding on `OnLoadGame` (pending seed hash == loaded rando hash, then clear pending, then `SaveManager::Instance->SaveSection(fileNum, sectionId, true)`). Auto-connect on the first `OnPlayerUpdate` after load. On `SLOT_CONNECTED`, check seed and slot against the save and disconnect on mismatch (client `isRightSaveLoaded`). `ShipInit::Init("IS_ARCHIPELIA")` so `COND_HOOK`s keyed on `ApSave::IsBound()` re-register.
- Acceptance: create an AP file, save, quit and reload: it reconnects to the same room/slot, a different slot is refused, and non-AP and old saves load unchanged (no section -> unbound). Copy/erase of files works. The section round-trips through save and load.

### B4: in-game bridge (last)
- Owns: `Archipelago/ApGameBridge.{h,cpp}`, patch `randomizer/hook_handlers.cpp` (accessor only).
- Scope: everything in section 1 that mutates or observes gameplay: receive queue (GI and instant modes, ice traps, index bookkeeping, resync with `Sync()` on load), check sending (`OnRandoSetCheckStatus` + resend on connect), external checks, goal (three triggers), DeathLink in and out, hint triggers (`OnRandoHintRevealed`, `OnShopSlotChange` + `IdentifyShopItem`, message-close polling switch), `OnOpenText` filter hooks for foreign-item, merchant and skulltula texts, notifications, Anchor sync off, data-storage `scene` key on `AfterSceneCommands`.
- Acceptance (local server, two slots or a second client): an item sent from the other slot is received once, also across save/reload and across a disconnect. Collecting a local check marks it on the server. A foreign item shows "You found X for Player" and gives nothing. A location `!collect`ed remotely opens in game. Ganon or win condition sends goal. DeathLink works both ways, with no echo loop. Reading a hint stone or shop slot creates the server hint.

### What the checker builds and verifies per batch
- Every batch: clean configure + build on Windows MSVC (and Linux gcc where CI allows); `clang-format` on changed files; `git diff --stat 9.3.1 -- . ':!soh/soh/Network/Archipelia' ':!docs'` shows **only** the files in that batch's owned list (B1: build files; B2: `RandomizerGet.h`, `randomizer.cpp`; B4: `hook_handlers.cpp`; others: none), and each patch hunk has an `// Archipelia` marker; no new file under `soh/assets`.
- B1: the build pulls the pinned SHAs (check `_deps/*/` git HEADs) and there is no valijson. The release package contains `networking/cacert.pem`. Smoke-connect to a local AP server.
- B2: run the fixture command; start a new file; walk to a gossip stone and the ToT altar; check a foreign-item chest gives nothing and does not assert (Debug build, so `assert` is live).
- B5: open each window; no ImGui ID clashes; CVars saved in `shipofharkinian.json` under `gRemote.Archipelia.*`.
- B3: save/load matrix (new AP file, old vanilla file, old rando file, copied AP file); inspect the save JSON for the `archipelia` section.
- B4: the full acceptance list above against a local server, plus one run with `SkipGetItemAnimation` = all and one with it off.

## Biggest risk

**Item and check timing outside the rando queue.** Received items use our own queue, and external checks are injected by firing the flag hooks. Both rely on 9.3.1 internals we cannot see from outside (the static `randomizerQueuedChecks`, player GI state, `OnItemReceive` ordering). A race can drop or duplicate an item, or mark a check without giving its local item. Mitigations: give only when `player->getItemId == GI_NONE` and the player is free, confirm through `OnItemReceive` before moving the index, test both GI modes, and keep Anchor's proven "instant give" mode as the fallback default. Second risk: settings drift (section 4); a missing `RSK_SHUFFLE_*` override silently creates locations AP does not know about.
