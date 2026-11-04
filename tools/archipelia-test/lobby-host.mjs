// Lobby mode: Archipelia's headless server plus its admin API (ws://127.0.0.1:<port>/archipelia/admin).
//
// Admin wire format (apps/desktop/server/README.md, packages/server/src/listener/admin):
//   -> { type: 'admin.hello', seq, token }          <- { type: 'admin.welcome', re, protocol, server }
//   -> { type: <request>, seq, ...params }          <- { type: 'admin.reply', re: seq, ok, result | error }
//   <- { type: 'lobby.detail', lobby }              (pushed after every lobby change)
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { freePort, killTree, log, onCleanup, sleep, spawnLogged } from './proc.mjs';

export class AdminClient {
  #socket;
  #seq = 1;
  #pending = new Map();
  lobbies = new Map(); // id -> last lobby.detail

  static async connect(url, token, timeoutMs = 60000) {
    const deadline = Date.now() + timeoutMs;
    let lastError = null;
    while (Date.now() < deadline) {
      try {
        const client = new AdminClient();
        await client.#open(url, token);
        return client;
      } catch (error) {
        lastError = error;
        await sleep(500);
      }
    }
    throw new Error(`the admin socket ${url} did not open: ${lastError?.message ?? 'timeout'}`);
  }

  #open(url, token) {
    return new Promise((resolve, reject) => {
      const socket = new WebSocket(url);
      this.#socket = socket;
      const fail = (error) => {
        for (const entry of this.#pending.values()) entry.reject(error);
        this.#pending.clear();
        reject(error);
      };
      socket.addEventListener('error', () => fail(new Error(`cannot connect to ${url}`)));
      socket.addEventListener('close', () => fail(new Error('the admin socket closed')));
      socket.addEventListener('message', (event) => this.#take(JSON.parse(String(event.data))));
      socket.addEventListener('open', () => {
        this.#request({ type: 'admin.hello', token }, 'admin.welcome').then(() => resolve(undefined), reject);
      });
    });
  }

  #take(message) {
    if (message.type === 'lobby.detail' && message.lobby) {
      this.lobbies.set(message.lobby.id, message.lobby);
      return;
    }
    if (message.type === 'error') {
      const error = new Error(`admin error ${message.code ?? ''}: ${message.message ?? ''}`);
      for (const entry of this.#pending.values()) entry.reject(error);
      this.#pending.clear();
      return;
    }
    const entry = this.#pending.get(message.re);
    if (!entry) return;
    this.#pending.delete(message.re);
    if (message.type === 'admin.reply' && message.ok === false) entry.reject(new Error(`${entry.type} failed: ${message.error}`));
    else entry.resolve(message);
  }

  #request(body, replyType) {
    const seq = this.#seq++;
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => { this.#pending.delete(seq); reject(new Error(`${body.type}: no reply in 30 s`)); }, 30000);
      this.#pending.set(seq, {
        type: body.type,
        resolve: (message) => { clearTimeout(timer); resolve(message); },
        reject: (error) => { clearTimeout(timer); reject(error); },
        replyType,
      });
      this.#socket.send(JSON.stringify({ ...body, seq }));
    });
  }

  // returns the `result` of the reply
  async call(type, params = {}) {
    const reply = await this.#request({ type, ...params }, 'admin.reply');
    return reply.result;
  }

  close() { try { this.#socket?.close(); } catch { /* already closed */ } }
}

// Starts the headless server on loopback with its own data folder. Returns { port, token, admin, server }.
export const startLobbyServer = async ({ main, dataDir, engineDir, logDir, port: wanted }) => {
  const port = wanted ?? await freePort();
  const env = {
    ...process.env,
    ARCHIPELIA_NETWORK: 'off',
    ARCHIPELIA_LOOPBACK: 'true',
    ARCHIPELIA_PORT: String(port),
    ARCHIPELIA_ENGINE_DIR: engineDir,
    ARCHIPELIA_ENGINE_AUTO: 'false',
    ARCHIPELIA_PUBLIC_LOOKUP: 'false',
    ARCHIPELIA_TLS_SELF_SIGNED: 'false', // plain ws on loopback, SoH's lobby client dials ws://
  };
  const server = spawnLogged({
    name: 'archipelia-server', file: join(logDir, 'archipelia-server.log'), cmd: process.execPath,
    args: [main, `--user-data=${dataDir}`, '--no-focus', '--muted'], env,
  });
  onCleanup('archipelia server', async () => {
    await server.kill();
  });
  const line = await server.waitFor(/lobby server on wss?:\/\/\S+:(\d+)/, 90000);
  log(`archipelia server up: ${line.trim()}`);
  const token = await readToken(dataDir);
  const admin = await AdminClient.connect(`ws://127.0.0.1:${port}/archipelia/admin`, token);
  onCleanup('admin socket', () => admin.close());
  log('admin socket open');
  return { port, token, admin, server };
};

const readToken = async (dataDir) => {
  const file = join(dataDir, 'Data', 'server', 'admin-token');
  for (let attempt = 0; attempt < 60; attempt += 1) {
    try {
      const text = readFileSync(file, 'utf8').trim();
      if (text !== '') return text;
    } catch { /* not written yet */ }
    await sleep(500);
  }
  throw new Error(`the admin token ${file} did not appear`);
};

// Creates an open-admission lobby on engine 0.6.7 for the allowed games and returns { id, code }.
// `listed`: show the lobby on the network (options.listed), so lobby.browse lists it and it has a join token.
export const createLobby = async (admin, { engine, roomPort, name = 'Autotest', allowedGames = ['Ship of Harkinian'], listed = false }) => {
  const lobby = await admin.call('lobby.create', {
    name,
    engine,
    options: {
      admission: 'open',
      allowUnlisted: true,
      allowedGames,
      listed,
      room: { kind: 'local', port: roomPort },
    },
  });
  if (!lobby?.code) throw new Error(`the lobby was not created: ${JSON.stringify(lobby)}`);
  log(`lobby ${lobby.id} created, code ${lobby.code}`);
  return { id: lobby.id, code: lobby.code };
};

// The lobby as the host sees it: { phase, members: [{ id, admission, trust, ready, slots: [{ state, ... }] }], worlds: [{ sha256, trust, consent, ... }] }.
export const getLobby = (admin, lobbyId) => admin.call('lobby.get', { lobbyId });

// The password of the room the lobby started, as a member gets it in lobby.started. The admin view (lobby.get) only
// carries room.passwordRef, the name of the secret; the headless server keeps its secrets in plain text in
// <dataDir>/secrets/secrets.json ({ <name>: { name, value, ... } }), so the host side reads the value there.
// Returns null when the room has no password. Never log the value.
export const roomPasswordOf = async (admin, lobbyId, dataDir) => {
  const ref = (await getLobby(admin, lobbyId))?.room?.passwordRef;
  if (!ref) return null;
  const file = join(dataDir, 'secrets', 'secrets.json');
  let value;
  try {
    value = JSON.parse(readFileSync(file, 'utf8'))?.[ref]?.value;
  } catch (error) {
    throw new Error(`the room password secret ${ref} cannot be read from ${file}: ${error.message}`);
  }
  if (typeof value !== 'string' || value === '') throw new Error(`the secrets file ${file} has no value for ${ref}`);
  return value;
};

// Unlisted worlds (trust.level 'unlisted') only count as ready once the host consents to their sha256.
export const consentWorld = (admin, lobbyId, sha256) => admin.call('world.consent', { lobbyId, sha256, allowed: true });

// Consents to every unlisted world of the lobby that has no consent yet. `consented` is a Set of the hashes already
// handled, kept by the caller across calls. Returns the lobby view it read.
export const consentUnlistedWorlds = async (admin, lobbyId, consented) => {
  const view = await getLobby(admin, lobbyId);
  for (const world of view?.worlds ?? []) {
    if (world.trust?.level === 'unlisted' && !world.consent && !consented.has(world.sha256)) {
      await consentWorld(admin, lobbyId, world.sha256);
      consented.add(world.sha256);
      log(`host consented to the unlisted world ${world.sha256}${world.game ? ` (${world.game})` : ''}`);
    }
  }
  return view;
};

// The server's reason when the lobby failed to generate or host (lobby.get: phase 'failed', failure { stage, message }),
// else null.
export const lobbyFailureOf = (view) => {
  if (view?.phase !== 'failed') return null;
  const failure = view.failure;
  return failure ? `the lobby failed to ${failure.stage}: ${failure.message}` : 'the lobby failed (no reason given)';
};

// Starts the session: generate the multiworld from the uploaded YAMLs and host the room.
export const startSession = (admin, lobbyId) => admin.call('lobby.start', { lobbyId });

export const sendRoomCommand = (admin, lobbyId, line) => admin.call('room.command', { lobbyId, line });

export const stopRoom = (admin, lobbyId) => admin.call('room.stop', { lobbyId });

export const stopLobbyServer = async (host, lobbyId) => {
  if (host.stopped) return;
  host.stopped = true;
  const { admin, server } = host;
  if (lobbyId) {
    try { await stopRoom(admin, lobbyId); } catch { /* no running room */ }
    try { await admin.call('lobby.close', { lobbyId }); } catch { /* already closed */ }
  }
  admin.close();
  await server.kill();
  killTree(server.pid);
};
