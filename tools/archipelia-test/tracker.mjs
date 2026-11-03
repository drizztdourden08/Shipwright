// A tiny second Archipelago client for the harness: a plain WebSocket JSON client (network protocol of Archipelago 0.6)
// that connects to the SoH slot as a Tracker with items_handling 0, so it receives nothing and changes nothing. It
// shows the harness what the server holds, which the game's own result.json cannot prove:
//   - checked locations (Connected.checked_locations, RoomUpdate.checked_locations), by name
//   - every Bounce with a tag (DeathLink), and it can send one
//   - the slot's client status (the data storage key _read_client_status_<team>_<slot>; 30 = goal) and PrintJSON "Goal"
// Why a Tracker and not a second slot: only the SoH slot's own state matters, and AP allows several clients on one
// slot. The server needs no extra seat and the SoH client keeps its own connection.
import { randomUUID } from 'node:crypto';
import { log, sleep } from './proc.mjs';

export const CLIENT_STATUS_GOAL = 30;

export class TrackerClient {
  #socket;
  #pending = new Map(); // Retrieved waiters, by key
  #dataPackage = null;
  #connected = null;
  checked = new Set(); // location ids
  bounces = [];        // { at, tags, data }
  goalLines = 0;       // PrintJSON "Goal" lines about our slot
  team = 0;
  slot = 0;

  // Connects, requests the data package of `game`, authenticates as `name`. Rejects on refusal or after timeoutMs.
  static async connect({ url, game, name, tags = ['Tracker'], version = '0.6.7', timeoutMs = 30000, password = null }) {
    const client = new TrackerClient();
    const [major, minor, build] = version.split('.').map(Number);
    await client.#open(url, { game, name, tags, password, version: { major, minor, build, class: 'Version' }, timeoutMs });
    return client;
  }

  #open(url, { game, name, tags, password, version, timeoutMs }) {
    return new Promise((resolve, reject) => {
      const socket = new WebSocket(url);
      this.#socket = socket;
      const timer = setTimeout(() => reject(new Error(`tracker: no Connected from ${url} in ${timeoutMs} ms`)), timeoutMs);
      const fail = (error) => { clearTimeout(timer); reject(error); };
      this.#connected = { resolve: () => { clearTimeout(timer); resolve(undefined); }, fail };
      socket.addEventListener('error', () => fail(new Error(`tracker: cannot connect to ${url}`)));
      socket.addEventListener('close', () => fail(new Error('tracker: the socket closed')));
      socket.addEventListener('message', (event) => {
        for (const packet of JSON.parse(String(event.data))) this.#take(packet, { game, name, tags, password, version });
      });
    });
  }

  #send(...packets) { this.#socket.send(JSON.stringify(packets)); }

  #take(packet, auth) {
    switch (packet.cmd) {
      case 'RoomInfo':
        this.#send({ cmd: 'GetDataPackage', games: [auth.game] });
        this.#send({
          cmd: 'Connect', password: auth.password ?? null, game: auth.game, name: auth.name, uuid: randomUUID(), version: auth.version,
          items_handling: 0, tags: auth.tags, slot_data: false,
        });
        break;
      case 'DataPackage':
        this.#dataPackage = packet.data?.games?.[auth.game] ?? null;
        break;
      case 'ConnectionRefused':
        this.#connected.fail(new Error(`tracker: the server refused ${auth.name}: ${(packet.errors ?? []).join(', ')}`));
        break;
      case 'Connected':
        this.team = packet.team;
        this.slot = packet.slot;
        for (const id of packet.checked_locations ?? []) this.checked.add(id);
        this.#connected.resolve();
        break;
      case 'RoomUpdate':
        for (const id of packet.checked_locations ?? []) this.checked.add(id);
        break;
      case 'Bounced':
        this.bounces.push({ at: Date.now(), tags: packet.tags ?? [], data: packet.data ?? {} });
        break;
      case 'PrintJSON':
        if (packet.type === 'Goal' && packet.slot === this.slot) this.goalLines += 1;
        break;
      case 'Retrieved':
        for (const [key, value] of Object.entries(packet.keys ?? {})) this.#pending.get(key)?.(value);
        break;
      default:
        break;
    }
  }

  // names of the checked locations of the game (needs the data package; ids without a name are skipped)
  checkedNames() {
    const names = new Map(Object.entries(this.#dataPackage?.location_name_to_id ?? {}).map(([name, id]) => [id, name]));
    return [...this.checked].map((id) => names.get(id)).filter((name) => name !== undefined).sort();
  }

  // Bounces with `tag` that arrived at or after `since` (ms epoch), optionally only those whose data.source is `source`
  bouncesSince(since, tag, source) {
    return this.bounces.filter((bounce) => bounce.at >= since && bounce.tags.includes(tag) && (source === undefined || bounce.data.source === source));
  }

  sendBounce(tags, data) {
    this.#send({ cmd: 'Bounce', tags, data });
    log(`tracker: Bounce ${tags.join(',')} ${JSON.stringify(data)}`);
  }

  // one data storage key, or undefined when the server has none
  get(key, timeoutMs = 10000) {
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => { this.#pending.delete(key); reject(new Error(`tracker: no Retrieved for ${key}`)); }, timeoutMs);
      this.#pending.set(key, (value) => { clearTimeout(timer); this.#pending.delete(key); resolve(value); });
      this.#send({ cmd: 'Get', keys: [key] });
    });
  }

  clientStatus() { return this.get(`_read_client_status_${this.team}_${this.slot}`); }

  // Polls `until()` every 500 ms. `until` may be async. Throws after limitSeconds.
  async waitFor(label, until, limitSeconds) {
    const end = Date.now() + limitSeconds * 1000;
    for (;;) {
      const value = await until();
      if (value) return value;
      if (Date.now() > end) throw new Error(`tracker: timeout waiting for ${label}`);
      await sleep(500);
    }
  }

  close() { try { this.#socket?.close(); } catch { /* already closed */ } }
}
