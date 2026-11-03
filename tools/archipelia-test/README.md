# Archipelia end-to-end harness

Unattended test of the Archipelia SoH build: SoH joins a real Archipelia lobby (or a plain Archipelago room), the host
sends it an item, and the harness checks that the item shows up in the game. It drives SoH through the autotest mode
described in `docs/archipelia/AUTOTEST.md` (config, `result.json`, `command.json`). Node 24, no npm dependencies, Windows only
(the game runs on a hidden desktop).

```text
node tools/archipelia-test/e2e.mjs --mode lobby|server --build X:/archipelia-soh/x64/Release --work <scratch dir>
     [--item "Progressive Hookshot"] [--timeout 600]
```

Exit code 0 is PASS, 1 is FAIL. Nothing appears on the user's screen and no process is left running.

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
   the same line to the MultiServer stdin. It waits for `watch[item].has === true` (or a new `received` entry with `given: true`),
   writes `{"cmd":"quit"}`, waits for the exit (killed after 60 s), stops the servers by pid tree, and closes the desktop.
5. Prints PASS or FAIL, harness phase timings, the time SoH spent in each stage, and the final `result.json`.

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
| `--slot` | `SoH1` (in server mode it must be a slot of the seed) |
| `--preset` | `Ship Beginner` (goes to the autotest config `options.preset`) |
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

`e2e.mjs` (flow and report), `lobby-host.mjs` (server and admin client), `room-host.mjs` (MultiServer), `game.mjs` (launch and result
polling), `run-folder.mjs`, `proc.mjs` (children, ports, cleanup), `hidden-desktop.ps1` (the launcher; prints `PID n`, `EXIT code`).
