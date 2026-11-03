// A second game in the lobby (`--second-game`), so the generated multiworld holds Ship of Harkinian plus one more game.
//
// The joiner is Archipelia's own fake lobby client (createFakeClient from packages/lobby-protocol, imported from its
// built dist). The fake client plays a script of lines, so the script is written here: hello -> welcome -> upload of
// the apworld, then of the player YAML (the world first, as the protocol says) -> ready.
//
// The game is ChecksFinder (tiny, no options needed). Clique, the usual smallest world, is not in the 0.6.7 bundle.
// ChecksFinder ships with Archipelago 0.6.7 (the engine bundle's `official` folder), but the lobby's generation only
// loads worlds that were uploaded to it, so the fake client uploads that apworld like SoH uploads its own. The world
// has no proof, so it is unlisted: the host must consent to it before the slot is ok, and this joiner does the
// host's consent while it waits (the admin socket is the host's).
import { createHash } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { pathToFileURL } from 'node:url';
import { log, sleep } from './proc.mjs';
import { consentUnlistedWorlds } from './lobby-host.mjs';

export const SECOND_GAME = 'ChecksFinder';
export const SECOND_SLOT = 'Second1';

// game -> the apworld in the engine bundle's `official` folder (the file name is the Python package, the hello's module)
const OFFICIAL_WORLDS = { ChecksFinder: 'checksfinder' };
// The official apworlds carry no world_version in archipelago.json (the server then skips that check), and the hello
// needs a SemVer.
const WORLD_VERSION = '0.0.0';

const yamlOf = (slot, game) => `name: ${slot}\ngame: ${game}\n${game}:\n  progression_balancing: 50\n`;

const scriptOf = ({ code, slot, game, module, apVersion, displayName }) => {
  const hello = {
    type: 'hello', seq: 1, protocol: { name: 'archipelia-lobby', versions: [1] }, lobby: { code }, resume: null,
    client: { id: 'archipelia-soh-e2e', name: 'Archipelia SoH e2e', version: '0.1.0', platform: { os: 'windows', arch: 'x64' } },
    player: { displayName }, archipelago: { version: apVersion }, capabilities: ['slots.yaml', 'worlds.upload'],
    worlds: [{ game, module, worldVersion: WORLD_VERSION, sha256: '$SW', size: '$SW_size' }],
    slots: [{ name: slot, game, yaml: { sha256: '$SY', size: '$SY_size' } }],
  };
  return [
    { dir: 'c2s', msg: hello },
    { dir: 's2c', msg: { type: 'welcome', re: 1, member: { id: '$member', token: '$token' }, need: ['$SW', '$SY'] } },
    { dir: 'c2s', msg: { type: 'upload.begin', seq: 2, sha256: '$SW', kind: 'world', size: '$SW_size' } },
    { dir: 's2c', msg: { type: 'upload.ready', re: 2, sha256: '$SW', offset: 0 } },
    { dir: 'c2s', msg: { type: 'upload.chunk', sha256: '$SW', offset: 0, data: '$data' } },
    { dir: 's2c', msg: { type: 'upload.done', sha256: '$SW', ok: true } },
    { dir: 'c2s', msg: { type: 'upload.begin', seq: 3, sha256: '$SY', kind: 'yaml', size: '$SY_size' } },
    { dir: 's2c', msg: { type: 'upload.ready', re: 3, sha256: '$SY', offset: 0 } },
    { dir: 'c2s', msg: { type: 'upload.chunk', sha256: '$SY', offset: 0, data: '$data' } },
    { dir: 's2c', msg: { type: 'upload.done', sha256: '$SY', ok: true } },
    { dir: 'c2s', msg: { type: 'ready', seq: 4, ready: true } },
  ];
};

const slotEntry = (view, slot) => view?.members?.flatMap((member) => member.slots ?? []).find((entry) => entry.name === slot);

const sha256Of = (bytes) => createHash('sha256').update(bytes).digest('hex');

// Joins the lobby as a second player and waits until the host sees the slot as ok. Returns { close }.
// `engineDir` is the engine bundle folder (it holds `official/<module>.apworld`).
export const joinSecondGame = async ({ archipelia, admin, lobbyId, port, code, apVersion, engineDir, slot = SECOND_SLOT, game = SECOND_GAME, timeoutSeconds = 90 }) => {
  const module = OFFICIAL_WORLDS[game];
  if (!module) throw new Error(`no official apworld is known for the second game "${game}" (known: ${Object.keys(OFFICIAL_WORLDS).join(', ')})`);
  const worldFile = join(engineDir, 'official', `${module}.apworld`);
  let worldBytes;
  try {
    worldBytes = new Uint8Array(readFileSync(worldFile));
  } catch (error) {
    throw new Error(`cannot read the ${game} apworld ${worldFile}: ${error.message}`);
  }
  const testing = await import(pathToFileURL(join(archipelia, 'packages/lobby-protocol/dist/testing.js')).href);
  const yamlBytes = new TextEncoder().encode(yamlOf(slot, game));
  const world = sha256Of(worldBytes);
  const yaml = sha256Of(yamlBytes);
  const kit = {
    files: [
      { name: 'SW', kind: 'world', bytes: worldBytes, sha256: world },
      { name: 'SY', kind: 'yaml', bytes: yamlBytes, sha256: yaml },
    ],
    values: { SW: world, SW_size: worldBytes.length, SY: yaml, SY_size: yamlBytes.length },
  };
  const scenario = { lines: scriptOf({ code, slot, game, module, apVersion, displayName: 'Second game' }) };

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
  log(`second game joined as ${slot} (${game}, ${module}.apworld uploaded), waiting until the host sees the slot as ok`);

  // the world is unlisted (no proof): the slot waits for the host's consent, so give it
  const consented = new Set();
  const end = Date.now() + timeoutSeconds * 1000;
  for (;;) {
    const view = await consentUnlistedWorlds(admin, lobbyId, consented);
    const entry = slotEntry(view, slot);
    if (entry?.state === 'ok') break;
    if (entry?.state === 'refused' || Date.now() > end) {
      real?.close();
      throw new Error(`the second game's slot ${slot} is "${entry?.state ?? 'missing'}" in the lobby (wanted ok)${entry?.reason ? `: ${entry.reason}` : ''}`);
    }
    await sleep(1000);
  }
  log(`second game slot ${slot} is ok`);
  return { slot, game, close: () => real?.close() };
};
