# Archipelia end-to-end harness

Unattended test of the Archipelia SoH build: SoH joins a real Archipelia lobby (or a plain Archipelago room), the host
sends it an item, and the harness checks that the item shows up in the game. It drives SoH through the autotest mode
described in `docs/archipelia/AUTOTEST.md` (config, `result.json`, `command.json`). Node 24, no npm dependencies, Windows only
(the game runs on a hidden desktop).

```text
node tools/archipelia-test/e2e.mjs --mode lobby|server --build X:/archipelia-soh/x64/Release --work <scratch dir>
     [--item "Progressive Hookshot"] [--timeout 600] [--no-second-game] [--no-extras] [--captures <dir>]
     [--file-select direct|human] [--import-yaml <player YAML>] [--lobby-auto]
```

Exit code 0 is PASS, 1 is FAIL. Nothing appears on the user's screen and no process is left running.

## Joining an external lobby (`join.mjs`, `cmd.mjs`)

For a lobby hosted by someone else (for example a multiworld on a VM) whose host consents and starts the session itself:

```text
node tools/archipelia-test/join.mjs --address <host:port> --code <code> --slot <name> --build <dir> --work <dir>
     [--preset "..."] [--import-yaml <file>] [--timeout 14400]
node tools/archipelia-test/cmd.mjs <work> check "<AP location name>" | quit | say "<text>"
```

`join.mjs` prepares the run folder like e2e, writes the lobby-mode config (no host, no second game, no extras), launches SoH
hidden, prints each stage change from `result.json` (also in `<work>/join.log`) and stays up until SoH exits, `quit`, or the
timeout (also written as `timeoutSeconds` in the config, so SoH itself never ends the session earlier); then it kills the process
tree and closes the desktop. `cmd.mjs` reads `commandPath` from `<work>/autotest-config.json`, waits for a pending command to be
consumed, writes the new one atomically and waits (at most 60 s) for the effect: a `check` prints one line once the name is in
`checksCollected` or `actionError` names it. Wrap `--address` as SoH expects (self-signed wss is trusted on first use).

## What it does

1. **Run folder** (`<work>/run`): copies the build output (`soh.exe`, `archipelia/`, `networking/`, `assets/`, everything but
   `.pdb/.lib/.exp`), `soh.o2r` (beside the exe, else `build/x64/soh/soh.o2r` above it) and a copy of the ROM archive
   `F:\Emulators\N64\ShipOfHarkinian\oot.o2r`. The original is only read. SoH on Windows takes its app directory from the working
   directory, so the process is started inside the run folder with a fresh `shipofharkinian.json`; the user's own SoH folder and config are
   never touched.
2. **Host**
   - `lobby`: starts Archipelia's headless server (`apps/desktop/dist/server/main.mjs --user-data=<work>/archipelia-data --no-focus --muted`)
     on loopback with `ARCHIPELIA_NETWORK=off`, `ARCHIPELIA_LOOPBACK=true`, `ARCHIPELIA_ENGINE_DIR=<engine bundle>`, plain ws, a free
     port. It reads `<data>/Data/server/admin-token`, connects to `ws://127.0.0.1:<port>/archipelia/admin` and creates a lobby
     (engine 0.6.7, admission `open`, `allowUnlisted`, `allowedGames: ["Ship of Harkinian"]`, local room on `--room-port`).
   - `server`: runs the bundle Python on `<ap-dir>/MultiServer.py <seed zip> --host 127.0.0.1 --port 38281 --disable_save` with stdin open.
3. **Game**: writes `<work>/autotest-config.json`, starts `soh.exe` with `ARCHIPELIA_AUTOTEST=<config>` through `hidden-desktop.ps1`
   (CreateDesktop in WinSta0, CreateProcess with `lpDesktop`, a job object that kills the game if the launcher dies, the desktop is closed after).
4. **Drive**: polls `result.json` once per second (hard timeout `--timeout`). Lobby: at `lobby-ready` (SoH only reports it once every own slot is `ok`) it reads the lobby
   (`lobby.get`), consents to every world with `trust.level === 'unlisted'` and no consent yet (`world.consent {lobbyId, sha256, allowed: true}`;
   an unlisted world's slot is not ready until the host allows it), starts the session
   (`lobby.start`), waits for `in-game`, then sends `/send <slot> <item>` with `room.command`. Server: waits for `in-game`, then writes
   the same line to the MultiServer stdin. In lobby mode the wait for `in-game` also polls `lobby.get` every 3 s and fails at once with the
   server's reason when the lobby phase is `failed` (`failure.stage` and `failure.message`, for example a generation error). It waits for `watch[item].has === true` (or a new `received` entry with `given: true`).
5. **Extras** (unless `--no-extras`, see below): check out, DeathLink out and in, goal.
6. Writes `{"cmd":"quit"}`, waits for the exit (killed after 60 s), stops the servers by pid tree, and closes the desktop.
7. Prints PASS or FAIL, harness phase timings, the extras' notes, the time SoH spent in each stage, and the final `result.json`.

### Second game (`--second-game`, default in lobby mode)

Before SoH starts, a second player joins the lobby so the generated room holds two games. The joiner is Archipelia's fake lobby
client (`createFakeClient` and `connectWebSocket`, imported from `<archipelia>/packages/lobby-protocol/dist/testing.js`; run
`node scripts/build.mjs` there if `dist` is missing). `second-game.mjs` writes the script (hello with the world, apworld upload,
YAML upload, ready). The game is **ChecksFinder** (`Second1`), a tiny world in the 0.6.7 engine bundle's `official` folder; the
lobby's generation only loads uploaded worlds, so the fake client uploads `official/checksfinder.apworld`. It has no proof, so it is
unlisted and the harness consents to it (`world.consent`) while it waits until `lobby.get` shows the slot `ok`; Clique is not in that
bundle. The lobby's `allowedGames` lists both games. Server mode has no second game (`--second-game` there is an error; the seed is pre-generated).

### Extras (check, DeathLink, goal)

After the item arrives, a tracker client (`tracker.mjs`) joins the room on the SoH slot with tags `Tracker` and `DeathLink` and
`items_handling 0`. It is plain WebSocket JSON (Archipelago network protocol), chosen over the admin API or the room console
because it reads the server's own state the same way in lobby and server mode and needs no output parsing. Then `steps.mjs` drives
SoH through `command.json` (`check`, `die`, `goal`; the config has `deathLink: true`) and checks the server side:

| Step | SoH does | The harness checks |
|---|---|---|
| check out | collects a Kokiri Forest chest (Mido's house chests, else the Kokiri Sword chest) with `SetCheckStatus(RCSHOW_COLLECTED)`, the call every pickup ends in | `checkCollected` set, the name in `checksSentNames`, and in the tracker's `checked_locations` (not there before) |
| DeathLink out | sets health to 0; the bridge sends the Bounce | `deathKilled`, a `DeathLink` Bounce with `data.source` = the slot at the tracker, then `dying: false` |
| DeathLink in | applies the death of a received Bounce | the tracker sends a `DeathLink` Bounce (source `e2e-harness`); `deathReceived` and `deathApplied`; echo guard: no Bounce from the slot within 4 s |
| goal | calls `ApGameBridge::Impl::ReachGoal()`, as the Ganon trigger does | `goalTriggered`, and ClientStatus 30 in `_read_client_status_<team>_<slot>` (or a `PrintJSON` `Goal` line) |

The action commands exist only in autotest mode (`Autotest/AutotestActions.cpp`); see `docs/archipelia/AUTOTEST.md`.

### Proofs (`--file-select human`, `--import-yaml <file>`)

Two autotest-only checks of paths a player takes (config `fileSelect`, `importYaml`; details in `docs/archipelia/AUTOTEST.md`):

- **`--file-select human`** (default `direct`; board I-9 AC4): SoH calls the Prepare seed function, then drives File Select with
  injected controller 0 presses only (empty file, Randomizer quest, Start Randomizer, name entry "Link" with END, open the new
  file, Yes). The run fails unless `result.json` shows `fileSelectPath: "human"`, `fileCreated: true`, `questType: "randomizer"`
  and `apBound: true`; the summary lists the number of presses and the stages.
- **`--import-yaml <file>`** (board I-13 AC3): the file (for example the Archipelago 0.6.7 template of the world, which starts with
  a BOM and uses weighted options and `random` values) is copied into the run folder as `import-player.yaml`; SoH runs
  `ParsePlayerYaml` on it against the shipped schema and applies it to the Options state before joining. No default preset is
  applied then (it would overwrite the imported values) unless `--preset` is given. The run fails unless `importYaml.ok` is true with
  no `errors`; the summary lists `applied` and every `skipped` line.

Both can be combined. The checks live in `proofs.mjs`.

### Captures (`--captures <dir>`)

Screenshots of SoH's Archipelia UI without anyone's desktop: SoH grabs its own rendered frame (DirectX 11 back buffer,
read inside an ImGui draw callback; see `docs/archipelia/AUTOTEST.md`, Captures) and writes PNGs. The run folder's
config gets a 1280x800 window and multi-viewports off (so no Archipelia window leaves the game window), and `holdJoin`: SoH
applies the options, then waits for the harness's `join` command, so the first pictures show the Connect column before any join.
In lobby mode the headless server then listens on port 38290 (the port the Lobby page's Local list browses) and the lobby is
shown on the network (`options.listed`), so the Auto list holds it.

| File | When | Page |
|---|---|---|
| `setup-auto.png` | lobby mode, before the join | menu, Connect column: Lobby on Local + Auto, after a browse, with the test lobby in the list |
| `setup-manual.png` | lobby mode, before the join | the same on Manual: address and lobby code fields |
| `setup-server.png` | server mode, before the join | menu, Connect column of Server mode with empty fields |
| `options.png` | the join has started | menu, the Archipelia page (the options column with the YAML preview) |
| `lobby-pending.png` (or `lobby-ready.png`) | lobby mode, the join reported, before the host consents | menu, the Archipelia page in lobby mode |
| `lobby-started.png` / `server.png` | after the item arrived and a `/hint <slot> <item>` room command | menu, the Archipelia page after Started / in server mode, connected |
| `console.png`, `hints.png` | right after | the Archipelia Console and Hints windows |

The summary lists each file with its size, or why it failed; a failed capture does not fail the run.

Admin messages used (all `{type, seq, ...}` on `/archipelia/admin`): `admin.hello`, `lobby.create`, `lobby.get`, `world.consent`, `lobby.start`, `room.command`,
`room.stop`, `lobby.close`.

## Options

| Option | Default |
|---|---|
| `--mode lobby\|server` | required |
| `--build <folder>` | required, the folder with `soh.exe` |
| `--work <folder>` | required, wiped parts: `run/` only; everything else is overwritten |
| `--item` | `Progressive Hookshot` |
| `--timeout` | `600` seconds, for the whole run |
| `--second-game` / `--no-second-game` | on in lobby mode, not available in server mode |
| `--extras` / `--no-extras` | on: check out, DeathLink in and out, goal after the item |
| `--lobby-auto` | off (lobby mode): SoH joins the first joinable lobby of the server's list (`lobby.auto: true`) instead of by the code; the lobby is shown on the network and the server uses port 38290 |
| `--captures <dir>` | off: PNG screenshots of the Archipelia pages into `<dir>` (see below) |
| `--file-select direct\|human` | `direct`: the calls File Select ends in; `human`: controller presses only (see Proofs) |
| `--import-yaml <file>` | off: a player YAML imported into the Options state before the join (see Proofs) |
| `--slot` | `SoH1` (in server mode it must be a slot of the seed) |
| `--preset` | `Rando Seed Settings - Beginner` (a SoH preset, Randomizer section; goes to the autotest config `options.preset`); none when `--import-yaml` is given |
| `--save-slot`, `--display-name` | `1`, `AutoTest` |
| `--archipelia` | `X:/archipelia` |
| `--engine-dir` | `<archipelia>/tooling/engine-bundle/dist/ap-0.6.7_py-3.12.14_win32-x64` |
| `--seed-zip` | the check5 seed (server mode) |
| `--ap-dir` | the check5 Archipelago copy that holds `custom_worlds/oot_soh.apworld` (server mode) |
| `--room-port` | `38281` |
| `--rom-o2r`, `--soh-o2r` | the user's `oot.o2r`; searched as above |

## Files in `<work>`

`e2e.log` (harness), `logs/archipelia-server.log`, `logs/multiserver.log`, `logs/hidden-desktop.log`, `result.json`, `command.json`
(while pending), `autotest-config.json`, `summary.txt`, and SoH's own logs under `run/logs`.

## Modules

`e2e.mjs` (flow and report), `join.mjs` / `cmd.mjs` (external lobby session and its commands), `lobby-host.mjs` (server and admin client), `room-host.mjs` (MultiServer), `game.mjs` (launch and result
polling, commands), `second-game.mjs` (second player), `tracker.mjs` (Archipelago tracker client), `steps.mjs` (extras), `proofs.mjs` (the two proofs),
`run-folder.mjs`, `proc.mjs` (children, ports, cleanup), `hidden-desktop.ps1` (the launcher; prints `PID n`, `EXIT code`).
