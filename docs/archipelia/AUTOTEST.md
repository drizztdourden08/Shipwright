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
  "options": { "preset": "Ship Beginner", "values": {} },   // applied to the Options page before the YAML is built
  "saveSlot": 1,                         // file 1..3, overwritten
  "resultPath": "C:/.../result.json",
  "commandPath": "C:/.../command.json",
  "timeoutSeconds": 600,
  "watchItems": ["Progressive Hookshot"]  // AP item names whose in-game effect the result reports
}
```

## Result (SoH writes, atomically: temp file + rename, at least once per second)

```json
{
  "stage": "booting|joining|lobby-pending|lobby-ready|room-connecting|connected|seed-ready|in-game|failed|done",
  "lobbyPhase": "Info|Hello|Uploading|Pending|Ready|Started|Failed|Idle",
  "apStatus": "Disconnected|Connecting|Connected|Failed",
  "slot": "SoH1", "team": 0, "slotId": 1,
  "room": { "address": "...", "seed": "..." },
  "lastReceivedIndex": 0,
  "received": [ { "index": 0, "item": "Progressive Hookshot", "from": "Server", "given": true } ],
  "watch": { "Progressive Hookshot": { "has": true, "detail": "INV_CONTENT(ITEM_HOOKSHOT)=ITEM_HOOKSHOT" } },
  "checksSent": 0,
  "error": null,
  "time": "2026-11-03T05:00:00Z"
}
```

## Commands (harness writes, SoH polls once per second, deletes after acting)

`{"cmd": "quit"}` saves nothing and exits cleanly; `{"cmd": "say", "text": "..."}` sends chat through the AP client.

## Flow inside SoH (autotest)

1. Boot straight past the title (existing boot-sequence CVars), audio muted, window small.
2. Apply `options`, set the slot CVar, select the mode, and join: `LobbyMode::Start(...)` or Server-mode Connect.
3. On seed ready: create a Randomizer file in `saveSlot` from the built seed and load it into gameplay (the same path
   File Select uses), so ApSave binds it and the bridge runs.
4. Report every received item, whether it was given, and the `watchItems` state from the save context.

## Harness flow

Lobby mode: start Archipelia's headless server (loopback, own user-data folder), create a lobby (engine 0.6.7, admission
open, allowUnlisted, game Ship of Harkinian) over the admin API, launch SoH, wait for `lobby-ready`, start the session,
wait for `in-game`, send `room.command {line: "/send SoH1 Progressive Hookshot"}`, wait for the watch item to be
`has: true`, send `quit`, stop everything, print PASS/FAIL with the result JSON. Server mode: same, but host a plain
Archipelago 0.6.7 room from a pre-generated seed and send the item through the room console.
