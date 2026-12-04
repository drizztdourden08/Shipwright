#!/usr/bin/env node
// Sends one command to a running join.mjs/e2e.mjs session and prints one line with the effect.
//   node tools/archipelia-test/cmd.mjs <work> check "<location>" | quit | say "<text>"
import { existsSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { readJson, writeAtomic } from './game.mjs';
import { sleep } from './proc.mjs';

const [workArg, name, ...rest] = process.argv.slice(2);
const argument = rest.join(' ');
if (!workArg || !['check', 'quit', 'say'].includes(name) || (name !== 'quit' && argument === '')) {
  console.error('usage: node cmd.mjs <work> check "<location>" | quit | say "<text>"');
  process.exit(2);
}
const config = readJson(join(resolve(workArg), 'autotest-config.json'));
if (!config) { console.error(`no autotest-config.json in ${resolve(workArg)}`); process.exit(2); }
const { commandPath, resultPath } = config;
const LIMIT = 60000;
const end = Date.now() + LIMIT;

const waitConsumed = async (label) => {
  while (existsSync(commandPath)) {
    if (Date.now() > end) { console.log(`FAIL ${label} in ${LIMIT / 1000} s`); return false; }
    await sleep(500);
  }
  return true;
};

const main = async () => {
  if (!(await waitConsumed('a previous command is still pending'))) return 1; // serialised
  const errorBefore = readJson(resultPath)?.actionError ?? null;
  const command = name === 'check' ? { cmd: 'check', location: argument } : name === 'say' ? { cmd: 'say', text: argument } : { cmd: 'quit' };
  writeAtomic(commandPath, JSON.stringify(command));
  if (name !== 'check') {
    if (!(await waitConsumed(`${name}: SoH did not take the command`))) return 1;
    console.log(`OK ${name} taken`);
    return 0;
  }
  while (Date.now() < end) {
    const result = readJson(resultPath);
    if ((result?.checksCollected ?? []).includes(argument)) {
      const sent = (result.checksSentNames ?? []).includes(argument);
      console.log(`OK check "${argument}" collected${sent ? ' and sent' : ' (not yet in checksSentNames)'}`);
      return 0;
    }
    if (result?.actionError && result.actionError !== errorBefore && result.actionError.includes(argument)) {
      console.log(`FAIL ${result.actionError}`);
      return 1;
    }
    await sleep(1000);
  }
  console.log(`FAIL check "${argument}": no effect within ${LIMIT / 1000} s (not in game yet, or the slot is not connected)`);
  return 1;
};

process.exit(await main());
