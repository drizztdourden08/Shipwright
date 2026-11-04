#!/usr/bin/env node
// Unattended end-to-end test of the Archipelia SoH build: join a real Archipelia lobby (or a plain Archipelago room),
// get an item sent from the host and see it appear in the game. See README.md and docs/archipelia/AUTOTEST.md.
//
//   node tools/archipelia-test/e2e.mjs --mode lobby|server --build X:/archipelia-soh/x64/Release --work <scratch dir>
//        [--item "Progressive Hookshot"] [--timeout 600] [--captures <dir>] [--lobby-auto]
import { copyFileSync, existsSync, mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { parseArgs } from 'node:util';
import { captureCommand, launchHidden, readJson, ResultWatcher, sendCommand, sendCommandAndWait, writeConfig } from './game.mjs';
import { consentUnlistedWorlds, createLobby, getLobby, lobbyFailureOf, roomPasswordOf, sendRoomCommand, startLobbyServer, startSession, stopLobbyServer } from './lobby-host.mjs';
import { log, onCleanup, portIsFree, runCleanups, setLogFile, sleep } from './proc.mjs';
import { prepareRunFolder } from './run-folder.mjs';
import { roomCommand, startRoom, stopRoom } from './room-host.mjs';
import { joinSecondGame, SECOND_GAME } from './second-game.mjs';
import { checkProofs } from './proofs.mjs';
import { runExtras } from './steps.mjs';
import { TrackerClient } from './tracker.mjs';

const SCRATCH = 'C:/Users/drizz/AppData/Local/Temp/claude/X--archipelia-soh/5403faba-07b0-4f00-900d-81a102acc912/scratchpad';

const { values: opt } = parseArgs({
  options: {
    mode: { type: 'string' },
    build: { type: 'string' },
    work: { type: 'string' },
    item: { type: 'string', default: 'Progressive Hookshot' },
    timeout: { type: 'string', default: '600' },
    slot: { type: 'string', default: 'SoH1' },
    preset: { type: 'string' },         // default "Rando Seed Settings - Beginner" (a SoH preset); none with --import-yaml (a preset would overwrite the imported values)
    'file-select': { type: 'string', default: 'direct' }, // direct: the calls File Select ends in; human: controller presses only
    'import-yaml': { type: 'string' },  // a player YAML (Archipelago template) imported into the Options state before the join
    'save-slot': { type: 'string', default: '1' },
    'display-name': { type: 'string', default: 'AutoTest' },
    archipelia: { type: 'string', default: 'X:/archipelia' },
    'engine-dir': { type: 'string' },
    'seed-zip': { type: 'string', default: `${SCRATCH}/check5/out/AP_53018729259027090195.zip` },
    'ap-dir': { type: 'string', default: `${SCRATCH}/check5/ap` },
    'room-port': { type: 'string', default: '38281' },
    'rom-o2r': { type: 'string', default: 'F:/Emulators/N64/ShipOfHarkinian/oot.o2r' },
    'soh-o2r': { type: 'string' },
    'second-game': { type: 'boolean' }, // lobby mode: a second player with another game; default on in lobby mode
    extras: { type: 'boolean' },        // check out, DeathLink in and out, goal after the item; default on
    captures: { type: 'string' },       // folder for PNG captures of the Archipelia pages (setup-*, options, lobby, server, console, hints)
    'lobby-auto': { type: 'boolean' },  // lobby mode: SoH joins the first joinable lobby of the server's list (Auto), not by the code
    help: { type: 'boolean', short: 'h', default: false },
  },
  allowNegative: true, // --no-second-game, --no-extras
});

const USAGE = 'usage: node e2e.mjs --mode lobby|server --build <folder with soh.exe> --work <scratch dir> [--item "Progressive Hookshot"] [--timeout 600]\n'
  + 'more: --slot SoH1 --preset "Rando Seed Settings - Beginner" --save-slot 1 --archipelia X:/archipelia --engine-dir <bundle> --seed-zip <zip> --ap-dir <AP copy with oot_soh.apworld>\n'
  + '      --room-port 38281 --rom-o2r <oot.o2r> --soh-o2r <soh.o2r> [--no-second-game] [--no-extras] [--captures <dir>]\n'
  + '      [--file-select direct|human] [--import-yaml <player YAML, e.g. the Archipelago template>] [--lobby-auto]';

if (opt.help || !['lobby', 'server'].includes(opt.mode ?? '') || !opt.build || !opt.work) {
  console.error(USAGE);
  process.exit(opt.help ? 0 : 2);
}

if (opt.mode === 'server' && opt['second-game']) {
  console.error('--second-game needs lobby mode: server mode plays a pre-generated seed');
  process.exit(2);
}

if (opt['lobby-auto'] && opt.mode !== 'lobby') {
  console.error('--lobby-auto needs lobby mode');
  process.exit(2);
}

if (!['direct', 'human'].includes(opt['file-select'])) {
  console.error('--file-select must be direct or human');
  process.exit(2);
}
if (opt['import-yaml'] && !existsSync(resolve(opt['import-yaml']))) {
  console.error(`--import-yaml: ${resolve(opt['import-yaml'])} does not exist`);
  process.exit(2);
}

const fwd = (path) => resolve(path).replaceAll('\\', '/');
const mode = opt.mode;
const secondGame = mode === 'lobby' && (opt['second-game'] ?? true);
const extras = opt.extras ?? true;
const item = opt.item;
const slot = opt.slot;
const timeoutSeconds = Number(opt.timeout);
const roomPort = Number(opt['room-port']);
const work = resolve(opt.work);
const build = resolve(opt.build);
const archipelia = resolve(opt.archipelia);
const engineDir = resolve(opt['engine-dir'] ?? join(archipelia, 'tooling/engine-bundle/dist/ap-0.6.7_py-3.12.14_win32-x64'));
const logDir = join(work, 'logs');
const resultPath = join(work, 'result.json');
const commandPath = join(work, 'command.json');
const configPath = join(work, 'autotest-config.json');
const captureDir = opt.captures ? resolve(opt.captures) : null;
const CAPTURE_WINDOW = { width: 1280, height: 800 }; // the size SoH runs at when captures are asked for
const lobbyAuto = mode === 'lobby' && opt['lobby-auto'] === true;
// The Local list of the Lobby page browses the default port; the lobby is shown on the network when the list is used.
const listLobby = mode === 'lobby' && (lobbyAuto || captureDir !== null);
const LOCAL_LOBBY_PORT = 38290;

const startedAt = Date.now();
const hardDeadline = startedAt + timeoutSeconds * 1000;
const phases = []; // harness-side timings
const phase = async (name, fn) => {
  const from = Date.now();
  log(`-- ${name}`);
  try { return await fn(); } finally { phases.push({ name, seconds: (Date.now() - from) / 1000 }); }
};

const finish = async (verdict) => {
  await runCleanups();
  const seconds = (Date.now() - startedAt) / 1000;
  const lines = [];
  lines.push('');
  lines.push(`${verdict.pass ? 'PASS' : 'FAIL'}  mode=${mode}  item="${item}"  slot=${slot}  second-game=${secondGame ? SECOND_GAME : 'no'}  extras=${extras}  total=${seconds.toFixed(1)}s`);
  if (verdict.reason) lines.push(`  ${verdict.pass ? 'note' : 'reason'}: ${verdict.reason}`);
  for (const note of verdict.notes ?? []) lines.push(`  ${note}`);
  lines.push('  harness phases:');
  for (const entry of phases) lines.push(`    ${entry.name.padEnd(28)} ${entry.seconds.toFixed(1)}s`);
  if (verdict.stages?.length) {
    lines.push('  SoH stages (time spent in each):');
    for (const entry of verdict.stages) lines.push(`    ${entry.stage.padEnd(28)} ${entry.seconds.toFixed(1)}s`);
  }
  if (captureDir) {
    lines.push(`  captures (${captureDir}):`);
    if (!captures.length) lines.push('    none');
    for (const entry of captures) {
      const what = entry.ok ? `${entry.file} (${entry.width}x${entry.height}${entry.panel ? `, ${entry.panel} panel` : ''})` : `FAILED: ${entry.error}`;
      lines.push(`    ${entry.name.padEnd(16)} ${what}`);
    }
  }
  lines.push(`  logs: ${logDir}`);
  lines.push('  final result.json:');
  lines.push(JSON.stringify(verdict.result ?? null, null, 2).replace(/^/gm, '    '));
  const text = lines.join('\n');
  console.log(text);
  try { writeFileSync(join(work, 'summary.txt'), `${text}\n`); } catch { /* the console has it */ }
  process.exit(verdict.pass ? 0 : 1);
};

let watcher = null;
let fatal = false;
const captures = []; // { name, page, ok, file, width, height, panel, error }
process.on('SIGINT', () => { if (!fatal) { fatal = true; void finish({ pass: false, reason: 'interrupted' }); } });
process.on('SIGTERM', () => { if (!fatal) { fatal = true; void finish({ pass: false, reason: 'terminated' }); } });
// last-ditch guard: nothing may run longer than the timeout plus a grace period for the teardown
setTimeout(() => { if (!fatal) { fatal = true; void finish({ pass: false, reason: 'harness watchdog expired', result: watcher?.last, stages: watcher?.timings() }); } }, timeoutSeconds * 1000 + 120000).unref();

// Asks SoH for a capture of `page` into <captures>/<name>.png. A capture that fails or times out is listed in the summary
// and does not fail the run; SoH failing or exiting meanwhile does.
const takeCapture = async (name, page, lobbyConnect) => {
  if (!captureDir) return;
  const file = fwd(join(captureDir, `${name}.png`));
  try {
    const entry = await captureCommand({ watcher, commandPath, resultPath, page, path: file, lobbyConnect });
    captures.push({ name, page, file, ok: entry?.ok === true, width: entry?.width, height: entry?.height, panel: entry?.panel, error: entry?.error ?? (entry ? null : 'no entry') });
    log(`capture ${name}: ${entry?.ok ? file : `failed (${entry?.error})`}`);
  } catch (error) {
    if (!/^(timeout|SoH did not take)/.test(error.message)) throw error;
    captures.push({ name, page, file, ok: false, error: error.message });
    log(`capture ${name}: ${error.message}`);
  }
};

const given = (result) => (result?.received ?? []).filter((entry) => entry.item === item && entry.given).length;
const watched = (result) => result?.watch?.[item]?.has === true;

const main = async () => {
  mkdirSync(work, { recursive: true });
  mkdirSync(logDir, { recursive: true });
  setLogFile(join(work, 'e2e.log'));
  rmSync(resultPath, { force: true });
  rmSync(commandPath, { force: true });
  if (captureDir) mkdirSync(captureDir, { recursive: true });
  log(`mode ${mode}, build ${build}, work ${work}, item "${item}", timeout ${timeoutSeconds}s`);

  const engineJson = JSON.parse(readFileSync(join(engineDir, 'engine.json'), 'utf8'));
  let lobbyHost = null;
  let lobbyInfo = null;
  let room = null;
  let tracker = null;

  const { run, exe } = await phase('prepare run folder', async () =>
    prepareRunFolder({ build, work, romO2r: resolve(opt['rom-o2r']), sohO2r: opt['soh-o2r'] ? resolve(opt['soh-o2r']) : undefined, window: captureDir ? CAPTURE_WINDOW : undefined }));

  const config = {
    mode,
    lobby: { address: '', code: '', displayName: opt['display-name'] },
    server: { address: `127.0.0.1:${roomPort}`, password: '' },
    slot,
    // with --import-yaml no preset unless asked for: the preset would overwrite the Randomizer settings the import just set
    options: { preset: opt.preset ?? (opt['import-yaml'] ? '' : 'Rando Seed Settings - Beginner'), values: {} },
    fileSelect: opt['file-select'],
    saveSlot: Number(opt['save-slot']),
    resultPath: fwd(resultPath),
    commandPath: fwd(commandPath),
    timeoutSeconds,
    watchItems: [item],
    deathLink: extras, // the DeathLink tag, for the check of deaths in and out
  };
  if (captureDir) {
    config.window = CAPTURE_WINDOW;
    config.holdJoin = true; // SoH stops before the join: setup-*.png show the Connect column as a player finds it
  }
  if (opt['import-yaml']) {
    // the run folder is wiped by prepareRunFolder, so the copy lives there; SoH reads it at the join
    copyFileSync(resolve(opt['import-yaml']), join(run, 'import-player.yaml'));
    config.importYaml = fwd(join(run, 'import-player.yaml'));
  }

  if (!(await portIsFree(roomPort))) throw new Error(`port ${roomPort} is in use (another room or lobby server is running?)`);

  if (mode === 'lobby') {
    if (listLobby && !(await portIsFree(LOCAL_LOBBY_PORT))) throw new Error(`port ${LOCAL_LOBBY_PORT} is in use: the Lobby page lists the Local server on it`);
    lobbyHost = await phase('start archipelia server', () => startLobbyServer({
      main: join(archipelia, 'apps/desktop/dist/server/main.mjs'),
      dataDir: join(work, 'archipelia-data'),
      engineDir,
      logDir,
      port: listLobby ? LOCAL_LOBBY_PORT : undefined,
    }));
    lobbyInfo = await phase('create lobby', () => createLobby(lobbyHost.admin, {
      engine: { id: engineJson.id, ap: engineJson.apVersion, python: engineJson.pythonVersion },
      roomPort,
      allowedGames: secondGame ? ['Ship of Harkinian', SECOND_GAME] : ['Ship of Harkinian'],
      listed: listLobby,
    }));
    config.lobby.address = `127.0.0.1:${lobbyHost.port}`;
    if (lobbyAuto) config.lobby.auto = true; // SoH browses the server and joins the first joinable lobby
    else config.lobby.code = lobbyInfo.code;
    onCleanup('lobby server', () => stopLobbyServer(lobbyHost, lobbyInfo.id));
    if (secondGame) {
      // a second player with another game (Archipelia's fake lobby client); it stays connected until the run ends
      const second = await phase('join second game', () => joinSecondGame({
        archipelia, admin: lobbyHost.admin, lobbyId: lobbyInfo.id, port: lobbyHost.port, code: lobbyInfo.code, apVersion: engineJson.apVersion, engineDir,
      }));
      onCleanup('second game client', () => second.close());
    }
  } else {
    room = await phase('start multiserver', () => startRoom({
      engineDir, apDir: resolve(opt['ap-dir']), seedZip: resolve(opt['seed-zip']), work, logDir, port: roomPort,
    }));
  }

  writeConfig(configPath, config);
  log(`autotest config written to ${configPath}`);

  // SoH refuses to run from a folder under %TEMP% (OTRGlobals::RunExtract, step WS_TEMP: a modal popup that waits for
  // a click). The work folder usually lives under %TEMP%, so the game gets its own existing TEMP outside the run folder.
  const gameTemp = join(work, 'tmp');
  mkdirSync(gameTemp, { recursive: true });
  const game = await phase('launch soh.exe', () => launchHidden({
    exe,
    cwd: run,
    logFile: join(logDir, 'hidden-desktop.log'),
    env: { ...process.env, ARCHIPELIA_AUTOTEST: fwd(configPath), SHIP_HOME: run, TEMP: gameTemp, TMP: gameTemp },
  }));
  watcher = new ResultWatcher({ resultPath, game, hardDeadline });

  if (captureDir) {
    // SoH has applied the options and holds the join: the Connect column as a player finds it, then the join itself
    await phase('capture setup', async () => {
      await watcher.waitFor('the join to be held', (r) => r.stage !== 'booting');
      if (mode === 'lobby') {
        await takeCapture('setup-auto', 'lobby', 'auto');     // Lobby on Local + Auto, with the test lobby in the list
        await takeCapture('setup-manual', 'lobby', 'manual'); // Manual: the address and code fields
      } else {
        await takeCapture('setup-server', 'server');          // the Server fields, empty
      }
      await sendCommandAndWait(commandPath, { cmd: 'join' });
    });
    // the Options page early: as soon as SoH has started to join
    await phase('capture options', async () => {
      await watcher.waitFor('the join to start', (r) => r.stage !== 'booting' && r.stage !== 'holding');
      await takeCapture('options', 'options');
    });
  }

  if (mode === 'lobby') {
    const joined = await phase('join lobby', () =>
      watcher.waitFor('stage lobby-pending or lobby-ready', (r) => r.stage === 'lobby-pending' || r.stage === 'lobby-ready'));
    // the Lobby panel before the session starts (an unlisted world keeps the slot pending until the host consents)
    if (captureDir) await phase('capture lobby', () => takeCapture(`lobby-${joined.stage === 'lobby-ready' ? 'ready' : 'pending'}`, 'lobby'));
    await phase('host consent', async () => {
      // An unlisted world only makes its slot ready once the host has consented to it, and SoH reports lobby-ready only
      // when its slot is ok: consent to each uploaded unlisted world while waiting for lobby-ready.
      // Every unlisted world counts, the second game's too (it also consents in joinSecondGame, before SoH starts).
      const consented = new Set();
      for (;;) {
        await consentUnlistedWorlds(lobbyHost.admin, lobbyInfo.id, consented);
        try {
          await watcher.waitFor('stage lobby-ready', (r) => r.stage === 'lobby-ready', 2);
          return;
        } catch (error) {
          if (!/^timeout/.test(error.message)) throw error;
        }
      }
    });
    await phase('start session', async () => {
      // the host may need a moment until the uploaded slot counts as ready
      for (let attempt = 0; ; attempt += 1) {
        try {
          const lobby = await startSession(lobbyHost.admin, lobbyInfo.id);
          log(`session started, lobby phase ${lobby?.phase ?? '?'}`);
          return;
        } catch (error) {
          if (attempt >= 20 || Date.now() > hardDeadline) throw error;
          log(`lobby.start refused (${error.message}), retrying`);
          await sleep(1500);
        }
      }
    });
  }
  // Lobby mode: also ask the server's admin view every 3 s, so a failed generation ends the run at once with the
  // server's reason instead of waiting for the hard timeout (SoH ends in the Failed lobby phase too, but this is faster
  // and works whatever SoH reports).
  const lobbyProbe = mode !== 'lobby' ? undefined : {
    probe: async () => {
      const reason = lobbyFailureOf(await getLobby(lobbyHost.admin, lobbyInfo.id));
      if (reason) throw new Error(reason);
    },
  };
  const inGame = await phase('generate and enter game', () =>
    watcher.waitFor('stage in-game', (r) => r.stage === 'in-game', undefined, lobbyProbe));

  // the autotest-only proofs (human File Select, template YAML import): the result must show them, or the run fails
  const proofNotes = checkProofs(inGame, { fileSelect: opt['file-select'], importYaml: opt['import-yaml'] });
  for (const line of proofNotes) log(line);

  const baselineGiven = given(inGame);
  const baselineHas = watched(inGame);
  if (baselineHas) log(`warning: "${item}" was already in the game before the send; a new given entry is required`);

  await phase('send item', async () => {
    const line = `/send ${slot} ${item}`;
    if (mode === 'lobby') {
      await sendRoomCommand(lobbyHost.admin, lobbyInfo.id, line);
      log(`room.command sent: ${line}`);
    } else {
      roomCommand(room, line);
      log(`multiserver console: ${line}`);
    }
  });

  let how = '';
  const final = await phase('item received in game', () => watcher.waitFor(`"${item}" in the game`, (r) => {
    if (baselineHas ? given(r) > baselineGiven : watched(r)) { how = baselineHas ? 'given entry' : 'watch.has'; return true; }
    if (given(r) > baselineGiven) { how = 'given entry (watch not true yet)'; return true; }
    return false;
  }, Math.max(60, (hardDeadline - Date.now()) / 1000)));

  if (captureDir) {
    await phase('captures in game', async () => {
      // a server-side hint for our slot, so the Hints window and the console have something to show
      const hint = `/hint ${slot} ${item}`;
      try {
        if (mode === 'lobby') await sendRoomCommand(lobbyHost.admin, lobbyInfo.id, hint);
        else roomCommand(room, hint);
        log(`room command sent: ${hint}`);
      } catch (error) {
        log(`hint command failed: ${error.message}`);
      }
      await sleep(3000);
      // the connection page: the Lobby panel after Started (lobby mode) or the Server panel connected (server mode)
      await takeCapture(mode === 'lobby' ? 'lobby-started' : 'server', mode === 'lobby' ? 'lobby' : 'server');
      await takeCapture('console', 'console');
      await takeCapture('hints', 'hints');
    });
  }

  let notes = [...proofNotes];
  if (extras) {
    // a tracker client on the SoH slot sees the server side of what SoH is asked to do (check, deaths, goal)
    // lobby mode: the room the lobby started has a password (server mode has none), read from the host side
    const password = mode === 'lobby' ? await roomPasswordOf(lobbyHost.admin, lobbyInfo.id, join(work, 'archipelia-data')) : null;
    tracker = await phase('connect tracker', () => TrackerClient.connect({
      url: `ws://127.0.0.1:${roomPort}`, game: 'Ship of Harkinian', name: slot, tags: ['Tracker', 'DeathLink'], version: engineJson.apVersion, password,
    }));
    onCleanup('tracker client', () => tracker.close());
    notes = [...notes, ...await runExtras({ watcher, commandPath, tracker, slot, hardDeadline, phase })];
  }

  const detail = final.watch?.[item]?.detail;
  const stages = watcher.timings();
  let exitNote = '';
  await phase('quit', async () => {
    sendCommand(commandPath, { cmd: 'quit' });
    const exit = await Promise.race([game.exited.then(() => 'exited'), sleep(60000).then(() => 'timeout')]);
    exitNote = exit === 'exited' ? 'soh.exe exited cleanly after quit' : 'soh.exe did not exit within 60 s and was killed';
    log(exitNote);
  });
  await phase('stop servers', async () => {
    if (lobbyHost) await stopLobbyServer(lobbyHost, lobbyInfo.id);
    if (room) await stopRoom(room);
  });
  const last = readJson(resultPath) ?? final;
  await finish({ pass: true, reason: `received via ${how}${detail ? `, ${detail}` : ''}; ${exitNote}`, notes, result: last, stages });
};

main().catch(async (error) => {
  if (fatal) return;
  fatal = true;
  log(`error: ${error instanceof Error ? error.stack ?? error.message : String(error)}`);
  const last = readJson(resultPath) ?? watcher?.last ?? null;
  await finish({ pass: false, reason: error instanceof Error ? error.message : String(error), result: last, stages: watcher?.timings() });
});
