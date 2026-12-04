# Archipelia autotest (unattended end-to-end test)

The owner's definition of done: the new SoH build connects through a real Archipelia lobby (and a plain Archipelago
room) and receives an item in game, tested unattended. Two pieces make that possible:

- **Autotest mode in SoH** (C++, `soh/soh/Network/Archipelia/Autotest/`): active only when the environment variable
  `ARCHIPELIA_AUTOTEST` holds the path of a config file. Without it nothing changes.
- **The harness** (`tools/archipelia-test/e2e.mjs`, Node, no dependencies): hosts the lobby or room, prepares a run
  folder, launches SoH on a hidden desktop, drives the test through the files below, and reports.

## Config (harness writes, SoH reads at start)

```json
{
  "mode": "lobby",                       // "lobby" | "server"
  "lobby": { "address": "127.0.0.1:38290", "code": "K7QM-4XT2", "displayName": "AutoTest" },
  "server": { "address": "127.0.0.1:38281", "password": "" },
  "slot": "SoH1",
  "options": { "preset": "Rando Seed Settings - Beginner", "values": {} },   // a SoH preset (Randomizer section only) then the values; the YAML is built from the Randomizer tab
  "saveSlot": 1,                         // file 1..3, overwritten
  "resultPath": "C:/.../result.json",
  "commandPath": "C:/.../command.json",
  "timeoutSeconds": 600,
  "watchItems": ["Progressive Hookshot"], // AP item names whose in-game effect the result reports
  "deathLink": true,                      // optional, default false: switch the DeathLink option (tag) on before connecting
  "window": { "width": 1280, "height": 800 }, // optional: window size (captures); default at most 640x480
  "fileSelect": "direct",                // optional: "direct" (default) | "human", see "File Select paths"
  "holdJoin": false,                     // optional: do everything up to the join, then wait for {"cmd": "join"} (stage "holding")
  "importYaml": "C:/.../player.yaml"     // optional: a player YAML imported into the Options state before the join, see "Template YAML import"
}
```

`lobby` takes `address` and exactly one way to name the lobby, the same two ways as the Lobby page:

- `"code": "K7QM-4XT2"`: Manual, the lobby code typed in (the default of the harness).
- `"joinToken": "<43 characters>"`: the join token a `lobby.browse` gave, joined without a code.
- `"auto": true`: Auto. SoH browses `address` (`lobby.browse`, a short connection of its own), then joins the first lobby
  the server calls joinable, by its join token. It fails with `no joinable lobby on <address>` when there is none, and
  with the server's error when the server is older than lobby-protocol 1.5.0 (`browse-unsupported`).

Optional `"localPort": 38290` sets the port the Lobby page's Local list browses (`localhost:<port>`, CVar
`gSettings.Archipelia.Lobby.LocalPort`, default 38290). The harness points it at its own lobby server, so another
Archipelia on this computer may keep the default port.

## Result (SoH writes, atomically: temp file + rename, at least once per second)

```json
{
  "stage": "booting|holding|joining|lobby-pending|lobby-ready|room-connecting|connected|seed-ready|in-game|failed|done",
  "lobbyPhase": "Info|Hello|Uploading|Pending|Ready|Started|Failed|Idle",
  "apStatus": "Disconnected|Connecting|Connected|Failed",
  "slot": "SoH1", "team": 0, "slotId": 1,
  "room": { "address": "...", "seed": "..." },
  "lastReceivedIndex": 0,
  "received": [ { "index": 0, "item": "Progressive Hookshot", "from": "Server", "given": true } ],
  "watch": { "Progressive Hookshot": { "has": true, "detail": "INV_CONTENT(ITEM_HOOKSHOT)=ITEM_HOOKSHOT" } },
  "checksSent": 0,
  "checksSentNames": [],                 // the same locations by name (sorted): sent by us, or already checked on the server
  "checkCollected": null,                // name of the check the "check" command collected last
  "checksCollected": [],                 // every check the "check" command collected, in order
  "deathKilled": false,                  // a death started that the "die" command caused
  "deathReceived": false,                // a DeathLink came in from another client (the bridge callback ran)
  "deathApplied": false,                 // ...and Link's game over started because of it
  "deathSource": "",                     // data.source of the received DeathLink
  "dying": false,                        // the game over state is not inactive right now
  "goalTriggered": false,                // the "goal" command called the bridge's goal function
  "actionError": null,                   // why check / die / goal could not be done (the harness fails at once)
  "fileSelectPath": "direct",            // "direct" | "human": how the file was made
  "fileCreated": true,                   // the file exists in saveSlot
  "questType": "randomizer",             // quest of the created file (null before it exists)
  "fileSelectStages": ["seedPrepared", "emptyFileSelected", "randomizerQuest", "startRandomizer", "nameConfirmed", "fileCreated", "confirmYes", "bound"], // human path only
  "fileSelectPresses": 14,               // human path only: controller presses injected
  "apBound": true,                       // human path only: ApSave bound the loaded file
  "importYaml": { "ok": true, "applied": 31, "skipped": ["progression_balancing: ..."], "errors": [], "slot": "Player{number}", "game": "Ship of Harkinian" }, // only with importYaml in the config
  "captures": [                          // one entry per finished "capture" command, in order
    { "page": "lobby", "path": "C:/.../lobby-pending.png", "ok": true, "panel": "lobby", "width": 1280, "height": 800, "error": null }
  ],
  "error": null,
  "time": "2026-11-03T05:00:00Z"
}
```

## Commands (harness writes, SoH polls once per second, deletes after acting)

`{"cmd": "join"}` starts the join that `holdJoin` held back (the options are already applied, the mode is set; Server mode
sets the address, name and password and connects now, lobby mode joins, or browses first with `lobby.auto`). Without a
held join it is ignored. `{"cmd": "quit"}` saves nothing and exits cleanly; `{"cmd": "say", "text": "..."}` sends chat through the AP client.

The action commands are queued and done on the first frame the game can take them (in game, slot connected). They exist
only in autotest mode (`Autotest/AutotestActions.cpp`); the bridge code itself has no test hooks.

- `{"cmd": "check"}` collects one real local check through the same call a pickup ends in:
  `ItemLocation::SetCheckStatus(RCSHOW_COLLECTED)` fires `OnRandoSetCheckStatus`, which the bridge turns into
  `ApClient::SendLocationChecks`. It is the last step of `RandomizerOnItemReceiveHandler` (a chest pickup); setting the
  chest flag instead would also run the get-item queue and animation, which need Link in the scene and free to act. The
  check is the first of KF Mido Top Left / Top Right / Bottom Left / Bottom Right Chest and KF Kokiri Sword Chest that the
  server knows as a location of this slot and that is still open. All are reachable at game start: Mido's house is never
  locked and the sword chest is in the forest itself (a preset can remove one, hence the list). The result then shows
  `checkCollected` and, once sent, the name in `checksSentNames`.
- `{"cmd": "check", "location": "<AP location name>"}` collects THAT location with the same call, when the server knows it
  as a location of this slot (`GetLocationId(name) >= 0`) and it is still missing. An unknown name, a location of another
  slot or one already checked sets `actionError` (`check "<name>": <reason>`). Several check commands may be queued; each is
  done in turn and added to `checksCollected` (`checkCollected` is the last). Without `location` the behaviour above applies.
  `tools/archipelia-test/cmd.mjs` sends it and waits for the effect.
- `{"cmd": "die"}` sets health to 0 once Link is free (not paused, not already dying), as the bridge does for a received
  DeathLink. The game runs its normal death; the bridge sees the game over state and sends the DeathLink itself. The
  result shows `deathKilled`.
- `{"cmd": "goal"}` calls `ApGameBridge::Impl::ReachGoal()`, the function the Ganon defeat and the credits scene call. It
  sends ClientStatus GOAL once per connect. The result shows `goalTriggered`.

### Captures

`{"cmd": "capture", "page": "options|lobby|server|console|hints", "path": "C:/.../x.png", "lobbyConnect": "auto|manual"}`
writes a PNG of the rendered frame with that Archipelia page open (`Autotest/AutotestCapture.cpp`, `Autotest/AutotestCaptureGpu.cpp`). Requests queue
and run one at a time:

1. **Show**: `options`, `lobby` and `server` all open the F1 menu on the one Archipelia page (the CVars
   `gSettings.Menu.ActiveHeader` and `gSettings.Menu.ArchipeliaSidebarSection`, as `ShowRandomizerSettingsMenu` does,
   then `SohMenu::Show`). The header has no left menu. The page has the Connection type (a Lobby | Server segmented
   control) alone on top, a separator, and two columns: the stepper on the left (lobby: Options, Join lobby, Host
   approval, Ready, Playing; server: Options, Connect, Playing) and on the right the title of the step, a bordered
   container with the step's content, and the action line (the status, and the one button). Which step a capture shows:
   `options` is the Options step (the Archipelago options; locked, but shown, when a session runs). Before the join,
   `lobby` and `server` are the Join lobby / Connect step (the Lobby on and Detection controls, the name, the lobby list
   or the manual fields; the server fields). After the join they are the step the session is at (Host approval, Ready or
   Playing; Playing in server mode), which is also where the Hints / Console / Status buttons and the read-only
   Archipelago options are. Switching the connection type would disconnect, so the page shows the run's mode, and the
   entry's `panel` says which mode was drawn. The capture forces the step with `ForcePageStep` (`Gui/PageSteps.h`) and
   clears it afterwards. `console` and `hints` close the menu and show the Archipelia Console or Hints window.
   The optional `lobbyConnect` (menu pages) puts the connection draft on Local with Auto or Manual detection for the
   capture (the `Archipelia.Lobby.Location` and `Archipelia.Lobby.ConnectMode` CVars; they go back afterwards), so a held
   join can be captured as a player sees it. The entry then also carries `lobbyConnect`.
2. **Settle**: at least 10 game frames and 1.5 s, so ImGui lays out and sizes the windows. With `lobbyConnect: "auto"`
   also until the lobby list has a lobby or an error, at most 10 s more (the Local list browses `localhost:38290`).
3. **Grab**: an always-present, never-drawn GuiWindow adds an ImGui draw callback to the main viewport's foreground draw
   list. ImGui renders that list last and LUS renders ImGui last (the game is an image in the "Main Game" window), so
   when the DirectX 11 backend runs the callback the bound render target is the swap chain's back buffer with the
   finished frame. The callback takes the device and context from `ImGui::GetPlatformIO().Renderer_RenderState`
   (`ImGui_ImplDX11_RenderState`, ImGui 1.91+), copies the target into a staging texture and maps it. No screen or
   window contents are read, so it works on the harness's hidden desktop. Other renderers (OpenGL) report an error.
4. **Write**: RGB PNG through zlib (already linked), written atomically; then the menu header/section and the
   visibility of the menu and both windows go back to what they were, and the entry is added to `captures`.

With multi-viewports on, ImGui moves a window that leaves the game window into its own OS window, which the grab does
not see; the harness therefore turns `gSettings.EnableMultiViewports` off and sets a 1280x800 window for capture runs.

An incoming DeathLink needs no command: with `deathLink: true` the bridge applies it. The autotest wraps
`ApBridgeCallbacks::onDeathLink` to set `deathReceived`, and credits the next game over to `deathApplied` (or to
`deathKilled` when it was our own kill). Echo guard: `ApClient` shares one 10 s window between sent and received
deaths, and ignores a Bounce whose `data.source` is its own slot name, so a death that came in is not sent back.

## File Select paths (`fileSelect`)

- **`direct`** (default, `Autotest/AutotestFileSelect.cpp`): on File Select's idle main menu, builds the seed with
  `ApSeedBuilder::Build`, then performs the calls the screens end in (erase the slot, default name, Randomizer quest,
  `Sram_InitSave`, then `FileChoose_LoadGame` through the select mode). Overwrites an occupied `saveSlot`.
- **`human`** (`Autotest/AutotestFileSelectHuman.cpp`, board I-9 AC4): proves the path a player takes. Once the AP snapshot
  is ready it takes the seed that `Archipelago/ApAutoSeed.cpp` built by itself on File Select (and builds it only if that has not happened; no second build), and from then on
  only presses buttons on controller 0. `ApFileSelect.cpp` keeps the prepared seed alive meanwhile, exactly as for a player;
  the run checks `PendingSeedIsActive()` before Start Randomizer. The press is added to controller 0's input for one frame
  at the top of `FileChoose_Main` (`OnFileChooseMain`, after the pad read, before the menu reads `press`/`rel.stick`), the
  same technique as the death menu's A press. One press per 4 frames (File Select runs at 20 Hz), each chosen from what
  the menu shows (`menuMode`, `configMode`, `selectMode`, cursors), never from a timer alone:

  | Screen | Press |
  |---|---|
  | main menu, cursor not on `saveSlot` | stick down / up |
  | main menu, cursor on the empty file | A (opens the quest menu) |
  | quest menu, Randomizer not shown | stick right (at most 8 times) |
  | quest menu, Randomizer shown | A |
  | randomizer menu | stick up if not on Start Randomizer, then A |
  | name entry (default name "Link") | START (cursor to END), A on END (the game runs `Sram_InitSave`) |
  | main menu, cursor on the new file | A |
  | confirm screen ("Yes" selected) | A (`FileChoose_LoadGame`) |

  Deviations, all things a player does elsewhere: the boot CVar `gEnhancements.LinkDefaultName = 1` (the game's own
  "default name" option, so the name entry starts with "Link"); the one-time preset modal of Start Randomizer is dismissed
  the way its "Got it, just let me play!" button does it (an ImGui modal takes no controller press). The run needs an
  empty `saveSlot` (the harness run folder is fresh). It fails with a clear error when the slot is occupied, the Randomizer
  quest never shows, the seed is no longer pending at Start Randomizer, a menu state does not change for 400 frames (20 s),
  the created file is not a Randomizer file (`questType`), or the loaded file is not bound by ApSave within 200 frames
  (`apBound`). `fileCreated`, `questType`, `fileSelectStages`, `fileSelectPresses` and `apBound` report the stages.

## Template YAML import (`importYaml`)

Board I-13 AC3. At the first frame, before the preset and `options.values` (which therefore still win) and before joining,
`Autotest/AutotestImportYaml.cpp` reads the file as it is (a UTF-8 BOM stays in the text; the parser has to handle it), runs
`ParsePlayerYaml` on it against the schema that ships with the build, and applies the result with
`OptionsState::ImportYamlText`, the call of the Options page's Import YAML button (values replaced; the slot name too, but
`slot` of the config is set after and wins). The documented behaviour of `ParsePlayerYaml` applies: a weighted option
`option: {value: weight}` takes the value with the highest weight (the first on a tie); `random` and `random-*` values,
options without a row (`start_inventory` ...), other games' sections and `requires`/`triggers` are left out. Result
`importYaml`: `ok`, `applied` (options of the game section that were taken), `skipped` (the parser's warnings, one line each),
`errors` (why the import failed: an unreadable file, a parse error, a wrong game), plus the file's `slot` and `game`. A failed
import ends the run (stage `failed`). With the harness, give no preset (`--preset`): the preset would overwrite the Randomizer settings the import just wrote.

## Flow inside SoH (autotest)

1. Boot straight past the title (existing boot-sequence CVars), audio muted, window small.
2. Import `importYaml` when given, apply `options`, set the slot CVar, select the mode, and join: `LobbyMode::Start(...)` or
   Server-mode Connect. With `holdJoin` it stops before the join (stage `holding`; Server mode also leaves the address,
   name and password untouched) and joins on the `join` command.
3. On seed ready: create a Randomizer file in `saveSlot` from the built seed and load it into gameplay (the same path
   File Select uses; see File Select paths), so ApSave binds it and the bridge runs.
4. Report every received item, whether it was given, and the `watchItems` state from the save context.
5. Do the action commands (`check`, `die`, `goal`) on request and report their effect (see Commands).
6. Capture Archipelia pages to PNG on request (see Captures).

## Joining an external lobby

`tools/archipelia-test/join.mjs` runs SoH against a lobby hosted elsewhere (its host consents and starts the session): lobby
mode with `address` and `code`, no host, no second game. `timeoutSeconds` of the config is the `--timeout` (default 14400 s),
so it is the longest session SoH allows before it fails the run; the commands above (`check` with `location`, `quit`, `say`)
drive it through `cmd.mjs`.

## Harness flow

Lobby mode: start Archipelia's headless server (loopback, own user-data folder), create a lobby (engine 0.6.7, admission
open, allowUnlisted, games Ship of Harkinian and the second game) over the admin API, join the second game, launch SoH,
wait for `lobby-ready`, start the session, wait for `in-game`, send `room.command {line: "/send SoH1 Progressive Hookshot"}`,
wait for the watch item to be `has: true`, run the extra steps below, send `quit`, stop everything, print PASS/FAIL with
the result JSON. Server mode: same, but host a plain Archipelago 0.6.7 room from a pre-generated seed (no second game) and
send the item through the room console.

**Captures** (`--captures <dir>`): the run uses a 1280x800 window with multi-viewports off, holds the join (`holdJoin`) and
asks for PNGs at fixed points. Before the join, in lobby mode `setup-auto.png` (Lobby on Local + Auto, with the test lobby
in the list) and `setup-manual.png` (Manual: address and code fields), in server mode `setup-server.png` (empty fields); then
the harness sends `join`. In lobby mode `--captures` and `--lobby-auto` start the headless server on port 38290 (the
Local list browses that port) and create the lobby shown on the network (`options.listed`), so `lobby.browse` lists it.
`--lobby-auto` also makes SoH join it by the list (`lobby.auto: true`) instead of by the code. After the join:
`options.png` as soon as the join starts; in lobby mode `lobby-pending.png` (or `lobby-ready.png`) when the join
reports, before the host consents; after the item arrived, the harness sends the room command `/hint <slot> <item>` (so
the Hints window and the console have content), waits 3 s, then takes `lobby-started.png` (lobby mode) or `server.png`
(server mode), `console.png` and `hints.png`. A capture that fails is listed in the summary and does not fail the run.

**Second game** (`--second-game`, the default in lobby mode; `--no-second-game` turns it off): before SoH starts, a second
player joins the lobby with Archipelia's own fake lobby client (`createFakeClient` from `packages/lobby-protocol`, imported
from its built `dist/testing.js`). The script is written in `second-game.mjs`: hello (no worlds), upload of a minimal YAML,
ready. The game is ChecksFinder, which ships in the 0.6.7 engine bundle (`official/checksfinder.apworld`), so no apworld is
uploaded and the slot has nothing to consent to. Clique, the usual smallest world, is not in the 0.6.7 bundle. The harness
waits until the host's lobby view shows the slot `ok`, so the generated room holds Ship of Harkinian and ChecksFinder.

**Extra steps** (`--no-extras` skips them; `deathLink: true` goes into the config). A tracker client (`tracker.mjs`) joins
the room on the SoH slot with tags `Tracker` and `DeathLink` and `items_handling 0`. It is plain WebSocket JSON per the
Archipelago network protocol, so it needs no admin API or console parsing and works the same in lobby and server mode
(several clients may share a slot, and it changes nothing). It reads `checked_locations` (`Connected`, `RoomUpdate`), every
`Bounced`, and the data storage key `_read_client_status_<team>_<slot>`.

1. **Check out**: command `check`; pass when `checkCollected` is set, the name is in `checksSentNames`, and the tracker
   sees that location checked on the server (and it was not checked before).
2. **DeathLink out**: command `die`; pass when `deathKilled` is true and the tracker receives a `DeathLink` Bounce whose
   `data.source` is the slot; then it waits for `dying: false` (Link respawned).
3. **DeathLink in**: the tracker sends a `DeathLink` Bounce (source `e2e-harness`); pass when `deathReceived` and
   `deathApplied` are true. Echo guard: no `DeathLink` Bounce with the slot as source may follow within 4 s.
4. **Goal**: command `goal`; pass when `goalTriggered` is true and the tracker reads ClientStatus 30 (goal) from the data
   storage key (or a `PrintJSON` of type `Goal` for the slot).

**Proofs** (`--file-select human`, `--import-yaml <file>`): both pass through to the config (`fileSelect`, `importYaml`; the YAML is
copied into the run folder as `import-player.yaml`, and the default preset is dropped when a YAML is imported). Once the stage is
`in-game`, `proofs.mjs` checks the result: `fileSelectPath: "human"`, `fileCreated`, `questType: "randomizer"`, `apBound`, and
`importYaml.ok` with no `errors`; any miss fails the run with the reason. The summary notes list the presses and stages, the number
of applied options and each skipped line.
