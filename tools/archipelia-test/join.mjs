#!/usr/bin/env node
// Joins an EXTERNAL Archipelia lobby (hosted elsewhere, which consents and starts the session itself) with SoH on a hidden
// desktop and stays up until SoH exits, a `quit` command (cmd.mjs) or the timeout. See README.md and docs/archipelia/AUTOTEST.md.
//
//   node tools/archipelia-test/join.mjs --address <host:port> --code <code> --slot <name> --build <dir> --work <dir>
//        [--preset "..."] [--import-yaml <file>] [--timeout 14400]
import { copyFileSync, existsSync, mkdirSync, rmSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { parseArgs } from 'node:util';
import { launchHidden, ResultWatcher, writeConfig } from './game.mjs';
import { log, runCleanups, setLogFile } from './proc.mjs';
import { prepareRunFolder } from './run-folder.mjs';

const { values: opt } = parseArgs({
  options: {
    address: { type: 'string' },
    code: { type: 'string' },
    slot: { type: 'string' },
    build: { type: 'string' },
    work: { type: 'string' },
    preset: { type: 'string' },
    'import-yaml': { type: 'string' },
    timeout: { type: 'string', default: '14400' },
    'save-slot': { type: 'string', default: '1' },
    'display-name': { type: 'string', default: 'AutoTest' },
    'rom-o2r': { type: 'string', default: 'F:/Emulators/N64/ShipOfHarkinian/oot.o2r' },
    'soh-o2r': { type: 'string' },
    help: { type: 'boolean', short: 'h', default: false },
  },
});

if (opt.help || !opt.address || !opt.code || !opt.slot || !opt.build || !opt.work) {
  console.error('usage: node join.mjs --address <host:port> --code <code> --slot <name> --build <dir> --work <dir> [--preset "..."] [--import-yaml <file>] [--timeout 14400]');
  process.exit(opt.help ? 0 : 2);
}
if (opt['import-yaml'] && !existsSync(resolve(opt['import-yaml']))) {
  console.error(`--import-yaml: ${resolve(opt['import-yaml'])} does not exist`);
  process.exit(2);
}

const fwd = (path) => resolve(path).replaceAll('\\', '/');
const work = resolve(opt.work);
const timeoutSeconds = Number(opt.timeout);
const resultPath = join(work, 'result.json');
const commandPath = join(work, 'command.json');
const configPath = join(work, 'autotest-config.json');

const main = async () => {
  mkdirSync(join(work, 'logs'), { recursive: true });
  mkdirSync(join(work, 'tmp'), { recursive: true });
  setLogFile(join(work, 'join.log'));
  rmSync(resultPath, { force: true });
  rmSync(commandPath, { force: true });

  const { run, exe } = prepareRunFolder({ build: resolve(opt.build), work, romO2r: resolve(opt['rom-o2r']), sohO2r: opt['soh-o2r'] ? resolve(opt['soh-o2r']) : undefined });
  const config = {
    mode: 'lobby',
    lobby: { address: opt.address, code: opt.code, displayName: opt['display-name'] },
    slot: opt.slot,
    options: { preset: opt.preset ?? (opt['import-yaml'] ? '' : 'Rando Seed Settings - Beginner'), values: {} },
    saveSlot: Number(opt['save-slot']),
    resultPath: fwd(resultPath),
    commandPath: fwd(commandPath),
    timeoutSeconds, // SoH fails the run after this many seconds: it is the session length, so it is the --timeout
  };
  if (opt['import-yaml']) {
    copyFileSync(resolve(opt['import-yaml']), join(run, 'import-player.yaml'));
    config.importYaml = fwd(join(run, 'import-player.yaml'));
  }
  writeConfig(configPath, config);

  const gameTemp = join(work, 'tmp');
  const game = await launchHidden({
    exe,
    cwd: run,
    logFile: join(work, 'logs', 'hidden-desktop.log'),
    env: { ...process.env, ARCHIPELIA_AUTOTEST: fwd(configPath), SHIP_HOME: run, TEMP: gameTemp, TMP: gameTemp },
  });
  const watcher = new ResultWatcher({ resultPath, game, hardDeadline: Date.now() + (timeoutSeconds + 60) * 1000 });
  log(`joining lobby ${opt.address} code ${opt.code} as ${opt.slot}; command path ${commandPath}`);
  try {
    await watcher.waitFor('the end of the session', (result) => result.stage === 'done', timeoutSeconds + 60);
    log('SoH finished (quit)');
  } catch (error) {
    log(error.message); // SoH exited, failed or timed out: the session is over either way
    process.exitCode = /exited while waiting/.test(error.message) ? 0 : 1;
  }
  log(`last result: ${JSON.stringify(watcher.last ?? null)}`);
};

main().catch((error) => { log(`FAIL ${error.message}`); process.exitCode = 1; }).finally(async () => {
  await runCleanups();
  process.exit(process.exitCode ?? 0);
});
