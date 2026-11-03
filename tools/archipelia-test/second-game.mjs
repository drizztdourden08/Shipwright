// A second game in the lobby (`--second-game`), so the generated multiworld holds Ship of Harkinian plus one more game.
//
// The joiner is Archipelia's own fake lobby client (createFakeClient from packages/lobby-protocol, imported from its
// built dist). The fake client plays a script of lines, so the script is written here: hello -> welcome -> upload of
// the player YAML -> ready. No apworld goes up: the game is one that ships with Archipelago 0.6.7 (the engine's
// `official` folder), so `hello.worlds` is empty and the slot has no world to verify or consent to.
//
// The game is ChecksFinder (tiny, no options needed). Clique, the usual smallest world, is not in the 0.6.7 bundle.
import { createHash } from 'node:crypto';
import { join } from 'node:path';
import { pathToFileURL } from 'node:url';
import { log, sleep } from './proc.mjs';
import { getLobby } from './lobby-host.mjs';

export const SECOND_GAME = 'ChecksFinder';
export const SECOND_SLOT = 'Second1';

const yamlOf = (slot, game) => `name: ${slot}\ngame: ${game}\n${game}:\n  progression_balancing: 50\n`;

const scriptOf = ({ code, slot, game, apVersion, displayName }) => {
  const hello = {
    type: 'hello', seq: 1, protocol: { name: 'archipelia-lobby', versions: [1] }, lobby: { code }, resume: null,
    client: { id: 'archipelia-soh-e2e', name: 'Archipelia SoH e2e', version: '0.1.0', platform: { os: 'windows', arch: 'x64' } },
    player: { displayName }, archipelago: { version: apVersion }, capabilities: ['slots.yaml'], worlds: [],
    slots: [{ name: slot, game, yaml: { sha256: '$SY', size: '$SY_size' } }],
  };
  return [
    { dir: 'c2s', msg: hello },
    { dir: 's2c', msg: { type: 'welcome', re: 1, member: { id: '$member', token: '$token' }, need: ['$SY'] } },
    { dir: 'c2s', msg: { type: 'upload.begin', seq: 2, sha256: '$SY', kind: 'yaml', size: '$SY_size' } },
    { dir: 's2c', msg: { type: 'upload.ready', re: 2, sha256: '$SY', offset: 0 } },
    { dir: 'c2s', msg: { type: 'upload.chunk', sha256: '$SY', offset: 0, data: '$data' } },
    { dir: 's2c', msg: { type: 'upload.done', sha256: '$SY', ok: true } },
    { dir: 'c2s', msg: { type: 'ready', seq: 3, ready: true } },
  ];
};

// The state of the second slot in the host's view of the lobby, or undefined while the member is not there.
const slotState = (view, slot) => view?.members?.flatMap((member) => member.slots ?? []).find((entry) => entry.name === slot)?.state;

// Joins the lobby as a second player and waits until the host sees the slot as ok. Returns { close }.
export const joinSecondGame = async ({ archipelia, admin, lobbyId, port, code, apVersion, slot = SECOND_SLOT, game = SECOND_GAME, timeoutSeconds = 90 }) => {
  const testing = await import(pathToFileURL(join(archipelia, 'packages/lobby-protocol/dist/testing.js')).href);
  const bytes = new TextEncoder().encode(yamlOf(slot, game));
  const sha256 = createHash('sha256').update(bytes).digest('hex');
  const kit = { files: [{ name: 'SY', kind: 'yaml', bytes, sha256 }], values: { SY: sha256, SY_size: bytes.length } };
  const scenario = { lines: scriptOf({ code, slot, game, apVersion, displayName: 'Second game' }) };

  // play() closes the socket when the script ends; the member should stay connected until the run is over
  let real = null;
  const client = testing.createFakeClient({
    scenario, kit, ignore: ['lobby.state', 'lobby.progress', 'slots.ok'], timeoutMs: 30000,
    connect: async () => {
      real = await testing.connectWebSocket(`ws://127.0.0.1:${port}/archipelia/lobby`);
      return { ...real, close: () => {} };
    },
  });
  const result = await client.play();
  if (!result.ok) {
    real?.close();
    throw new Error(`the second game (${game}) could not join the lobby: ${result.failure}`);
  }
  log(`second game joined as ${slot} (${game}), waiting until the host sees the slot as ok`);

  const end = Date.now() + timeoutSeconds * 1000;
  let state;
  for (;;) {
    state = slotState(await getLobby(admin, lobbyId), slot);
    if (state === 'ok') break;
    if (state === 'refused' || Date.now() > end) {
      real?.close();
      throw new Error(`the second game's slot ${slot} is "${state ?? 'missing'}" in the lobby (wanted ok)`);
    }
    await sleep(1000);
  }
  log(`second game slot ${slot} is ok`);
  return { slot, game, close: () => real?.close() };
};
