#!/usr/bin/env node
// Build oot_soh.apworld from the community source pinned in apworld.lock.json, reproducibly.
//
// Steps: fetch the pinned commit's worlds/oot_soh (sparse, partial git clone), add the archipelago.json manifest,
// zip it with fixed timestamps and sorted entries. The same commit gives the same bytes, so the same sha256, on any
// machine. No npm dependencies; needs Node 20 or newer and git (unless --source is given).
//
// The layout and the manifest follow the Archipelia client-kit's buildApworld (packages/client-kit, apworld
// assembly): one top-level folder named after the module, the manifest inside it, entries sorted by code unit,
// 1980-01-01 00:00:00, mode 0644 made on Unix, no folder entries, LF line endings in text files. One difference:
// entries are STORED, not deflated. The client-kit uses fflate (pure JavaScript) for a byte-stable deflate; this
// script has no dependency, and the deflate output of Node's zlib can change with the Node build, so it stores.
//
// archipelago.json (every field Archipelago 0.6.7 reads or validates, worlds/Files.py APWorldContainer):
//   game                 required, must equal the game the world registers
//   world_version        "major.minor.build", from the lock
//   minimum_ap_version   from the lock
//   authors              only when the upstream manifest has them (a list of texts)
//   version              7   (container_version of AP 0.6.7)
//   compatible_version   7   (AP refuses a file whose compatible_version is above its own container version)
// maximum_ap_version is left out on purpose: the lobby requires the lobby's AP version to be inside the range.
//
// Usage:
//   node tools/apworld/build-apworld.mjs [--out <dir>] [--lock <file>] [--source <worlds/oot_soh folder>]
// Defaults: --out <repo>/build/archipelia-apworld, --lock tools/apworld/apworld.lock.json next to this file.
// Output: <out>/<module>.apworld. One JSON line goes to stdout: { file, module, sha256, size, commit, manifest }.
// When GITHUB_OUTPUT is set, sha256, size and file are appended to it.

import { createHash } from 'node:crypto';
import { execFileSync } from 'node:child_process';
import { appendFileSync, existsSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, rmSync, writeFileSync, lstatSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { basename, dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO_ROOT = resolve(HERE, '..', '..');

// Archipelago 0.6.7 container_version (worlds/Files.py). A manifest of this version is what "Build APWorlds" writes.
const CONTAINER_VERSION = 7;
const MANIFEST_FILE = 'archipelago.json';
const TEXT_EXTENSIONS = new Set(['.py', '.json', '.md', '.txt', '.yaml', '.yml', '.toml', '.cfg', '.ini', '.pyi']);
const SKIPPED_NAMES = new Set(['__pycache__', '.git', '.DS_Store', 'Thumbs.db']);
const SKIPPED_ENDINGS = ['.pyc', '.pyo'];
const MODULE_NAME = /^[A-Za-z_][A-Za-z0-9_]*$/;
const COMMIT = /^[0-9a-f]{40}$/;
const WORLD_VERSION = /^\d+\.\d+\.\d+$/;
const AP_VERSION = /^\d+\.\d+\.\d+$/;
const ZIP_TIME = 0x0000; // 00:00:00
const ZIP_DATE = 0x0021; // 1980-01-01
const ZIP_MODE_ATTRIBUTES = (0o100644 << 16) >>> 0;

const fail = (message) => {
  throw new Error(message);
};

const parseArgs = (argv) => {
  const options = { out: join(REPO_ROOT, 'build', 'archipelia-apworld'), lock: join(HERE, 'apworld.lock.json'), source: null };
  for (let index = 0; index < argv.length; index += 1) {
    const flag = argv[index];
    const value = argv[index + 1];
    if (flag === '--out' || flag === '--lock' || flag === '--source') {
      if (value === undefined) fail(`${flag} needs a value.`);
      options[flag.slice(2)] = resolve(value);
      index += 1;
    } else {
      fail(`Unknown argument "${flag}". Usage: build-apworld.mjs [--out <dir>] [--lock <file>] [--source <worlds/oot_soh folder>]`);
    }
  }
  return options;
};

const readLock = (lockPath) => {
  const lock = JSON.parse(readFileSync(lockPath, 'utf8'));
  for (const key of ['repo', 'path', 'commit', 'game', 'worldVersion', 'minimumApVersion']) {
    if (typeof lock[key] !== 'string' || lock[key] === '') fail(`${lockPath}: "${key}" must be a non-empty text.`);
  }
  if (!COMMIT.test(lock.commit)) fail(`${lockPath}: "commit" must be a full 40 character lowercase SHA, not a branch or a short SHA.`);
  if (!WORLD_VERSION.test(lock.worldVersion)) fail(`${lockPath}: "worldVersion" must look like 1.4.2.`);
  if (!AP_VERSION.test(lock.minimumApVersion)) fail(`${lockPath}: "minimumApVersion" must look like 0.6.7.`);
  const module = basename(lock.path);
  if (!MODULE_NAME.test(module)) fail(`${lockPath}: the last part of "path" (${module}) must be a Python package name.`);
  return { ...lock, module };
};

const git = (cwd, ...args) =>
  execFileSync('git', ['-c', 'core.autocrlf=false', '-c', 'core.symlinks=false', ...args], { cwd, encoding: 'utf8', stdio: ['ignore', 'pipe', 'inherit'] });

// Sparse, shallow, blob-filtered fetch of exactly the pinned commit. Returns the folder of the world.
const fetchPinned = (lock, scratch) => {
  const checkout = join(scratch, 'checkout');
  mkdirSync(checkout);
  git(checkout, 'init', '--quiet');
  git(checkout, 'remote', 'add', 'origin', lock.repo);
  git(checkout, 'sparse-checkout', 'set', lock.path);
  git(checkout, 'fetch', '--quiet', '--depth', '1', '--filter=blob:none', 'origin', lock.commit);
  git(checkout, '-c', 'advice.detachedHead=false', 'checkout', '--quiet', '--detach', 'FETCH_HEAD');
  const head = git(checkout, 'rev-parse', 'HEAD').trim();
  if (head !== lock.commit) fail(`Fetched ${head}, but the lock pins ${lock.commit}.`);
  return { dir: join(checkout, ...lock.path.split('/')), files: listTracked(checkout, lock.path) };
};

// The files git tracks under the world folder (a symlink or submodule is refused), as paths relative to it.
const listTracked = (checkout, worldPath) => {
  const listing = git(checkout, 'ls-tree', '-r', '-z', 'HEAD', '--', worldPath);
  const files = [];
  for (const record of listing.split('\0')) {
    if (record === '') continue;
    const tab = record.indexOf('\t');
    const [mode] = record.slice(0, tab).split(' ');
    const path = record.slice(tab + 1);
    if (mode !== '100644' && mode !== '100755') fail(`"${path}" has git mode ${mode}; only regular files can go into the apworld.`);
    files.push(path.slice(worldPath.length + 1));
  }
  return files;
};

// --source: walk a local folder. Used to build offline or from a checkout the caller already has.
const listFolder = (root, prefix = '') => {
  const files = [];
  for (const name of readdirSync(join(root, prefix)).sort()) {
    const relative = prefix === '' ? name : `${prefix}/${name}`;
    const stat = lstatSync(join(root, relative));
    if (stat.isSymbolicLink()) fail(`"${relative}" is a link; only regular files can go into the apworld.`);
    if (stat.isDirectory()) files.push(...listFolder(root, relative));
    else files.push(relative);
  }
  return files;
};

// When --source sits inside a git checkout, its HEAD must be the pinned commit.
const checkSourceCommit = (source, lock) => {
  let head = null;
  try {
    head = git(source, 'rev-parse', 'HEAD').trim();
  } catch {
    process.stderr.write(`build-apworld: ${source} is not in a git checkout, so the pinned commit ${lock.commit} cannot be checked.\n`);
    return;
  }
  if (head !== lock.commit) fail(`--source is at ${head}, but the lock pins ${lock.commit}. Check out the pinned commit.`);
};

const skipped = (path) => {
  const parts = path.split('/');
  return parts.some((part) => SKIPPED_NAMES.has(part)) || SKIPPED_ENDINGS.some((ending) => path.endsWith(ending));
};

const checkEntryPath = (path) => {
  const bad =
    path === '' || path.startsWith('/') || path.includes('\\') || path.includes('\0') || path.endsWith('/') ||
    path.split('/').some((part) => part === '' || part === '.' || part === '..') || /[^\x20-\x7e]/.test(path);
  if (bad) fail(`"${path}" is not a safe, plain ASCII relative file path for an apworld entry.`);
};

const normalizeLineEndings = (path, bytes) => {
  const dot = path.lastIndexOf('.');
  if (dot < 0 || !TEXT_EXTENSIONS.has(path.slice(dot).toLowerCase())) return bytes;
  const out = [];
  for (let index = 0; index < bytes.length; index += 1) {
    if (bytes[index] === 0x0d && bytes[index + 1] === 0x0a) continue;
    out.push(bytes[index]);
  }
  return out.length === bytes.length ? bytes : Buffer.from(out);
};

const compareByCodeUnit = (a, b) => (a < b ? -1 : a > b ? 1 : 0);

const manifestFor = (lock, upstream) => {
  if (upstream !== null) {
    // The pin wins, but an upstream manifest that disagrees means the lock and the source drifted apart.
    const wants = { game: lock.game, world_version: lock.worldVersion, minimum_ap_version: lock.minimumApVersion };
    for (const [key, expected] of Object.entries(wants)) {
      if (upstream[key] !== undefined && upstream[key] !== expected) {
        fail(`The pinned source says ${key} = ${JSON.stringify(upstream[key])}, the lock says ${JSON.stringify(expected)}. Update apworld.lock.json.`);
      }
    }
  }
  const authors = upstream?.authors;
  if (authors !== undefined && !(Array.isArray(authors) && authors.every((author) => typeof author === 'string'))) {
    fail('"authors" in the upstream archipelago.json must be a list of texts.');
  }
  // Same key order as the client-kit's buildArchipelagoJson.
  return {
    game: lock.game,
    world_version: lock.worldVersion,
    minimum_ap_version: lock.minimumApVersion,
    ...(authors === undefined ? {} : { authors }),
    version: CONTAINER_VERSION,
    compatible_version: CONTAINER_VERSION,
  };
};

const CRC_TABLE = (() => {
  const table = new Uint32Array(256);
  for (let n = 0; n < 256; n += 1) {
    let c = n;
    for (let k = 0; k < 8; k += 1) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    table[n] = c >>> 0;
  }
  return table;
})();

const crc32 = (bytes) => {
  let crc = 0xffffffff;
  for (const byte of bytes) crc = CRC_TABLE[(crc ^ byte) & 0xff] ^ (crc >>> 8);
  return (crc ^ 0xffffffff) >>> 0;
};

// A zip of stored entries: nothing in it depends on a compressor, a clock, a locale or the host file system.
const zipStored = (entries) => {
  const sorted = [...entries].sort((a, b) => compareByCodeUnit(a.path, b.path));
  sorted.forEach(({ path }, index) => {
    checkEntryPath(path);
    if (index > 0 && sorted[index - 1].path === path) fail(`"${path}" appears twice in the apworld.`);
  });
  const parts = [];
  const central = [];
  let offset = 0;
  for (const { path, bytes } of sorted) {
    const name = Buffer.from(path, 'ascii');
    const crc = crc32(bytes);
    const local = Buffer.alloc(30);
    local.writeUInt32LE(0x04034b50, 0);
    local.writeUInt16LE(10, 4); // version needed: 1.0, stored
    local.writeUInt16LE(0, 6); // flags
    local.writeUInt16LE(0, 8); // method: stored
    local.writeUInt16LE(ZIP_TIME, 10);
    local.writeUInt16LE(ZIP_DATE, 12);
    local.writeUInt32LE(crc, 14);
    local.writeUInt32LE(bytes.length, 18);
    local.writeUInt32LE(bytes.length, 22);
    local.writeUInt16LE(name.length, 26);
    local.writeUInt16LE(0, 28); // extra field length
    const header = Buffer.alloc(46);
    header.writeUInt32LE(0x02014b50, 0);
    header.writeUInt16LE((3 << 8) | 10, 4); // made by: Unix
    header.writeUInt16LE(10, 6);
    header.writeUInt16LE(0, 8);
    header.writeUInt16LE(0, 10);
    header.writeUInt16LE(ZIP_TIME, 12);
    header.writeUInt16LE(ZIP_DATE, 14);
    header.writeUInt32LE(crc, 16);
    header.writeUInt32LE(bytes.length, 20);
    header.writeUInt32LE(bytes.length, 24);
    header.writeUInt16LE(name.length, 28);
    header.writeUInt32LE(ZIP_MODE_ATTRIBUTES, 38);
    header.writeUInt32LE(offset, 42);
    central.push(header, name);
    parts.push(local, name, bytes);
    offset += local.length + name.length + bytes.length;
  }
  const centralBytes = Buffer.concat(central);
  const end = Buffer.alloc(22);
  end.writeUInt32LE(0x06054b50, 0);
  end.writeUInt16LE(sorted.length, 8);
  end.writeUInt16LE(sorted.length, 10);
  end.writeUInt32LE(centralBytes.length, 12);
  end.writeUInt32LE(offset, 16);
  if (offset + centralBytes.length > 0xfffffff0 || sorted.length > 0xfff0) fail('The apworld is too large for a plain zip.');
  return Buffer.concat([...parts, centralBytes, end]);
};

const main = () => {
  const options = parseArgs(process.argv.slice(2));
  const lock = readLock(options.lock);
  const scratch = mkdtempSync(join(tmpdir(), 'oot-soh-apworld-'));
  try {
    let world;
    if (options.source === null) {
      world = fetchPinned(lock, scratch);
    } else {
      checkSourceCommit(options.source, lock);
      world = { dir: options.source, files: listFolder(options.source) };
    }
    if (!existsSync(join(world.dir, '__init__.py'))) fail(`${world.dir} has no __init__.py, so it is not the ${lock.module} package.`);

    let upstream = null;
    const entries = [];
    for (const relative of world.files) {
      if (skipped(relative)) continue;
      const bytes = readFileSync(join(world.dir, ...relative.split('/')));
      if (relative === MANIFEST_FILE) {
        upstream = JSON.parse(bytes.toString('utf8'));
        continue; // replaced by the manifest written below
      }
      entries.push({ path: `${lock.module}/${relative}`, bytes: normalizeLineEndings(relative, bytes) });
    }
    if (world.files.includes('.apignore')) {
      process.stderr.write('build-apworld: the world has an .apignore; it is not applied here and the file is packed as is.\n');
    }

    // The manifest's game must be the game the world registers, or Archipelago would load it under another name.
    const quoted = [`"${lock.game}"`, `'${lock.game}'`];
    const registers = entries.some(({ path, bytes }) => path.endsWith('.py') && quoted.some((text) => bytes.toString('utf8').includes(text)));
    if (!registers) fail(`No .py file of ${lock.module} contains the game name "${lock.game}". Check "game" in apworld.lock.json.`);

    const manifest = manifestFor(lock, upstream);
    entries.push({ path: `${lock.module}/${MANIFEST_FILE}`, bytes: Buffer.from(`${JSON.stringify(manifest, null, 2)}\n`, 'utf8') });

    const bytes = zipStored(entries);
    const sha256 = createHash('sha256').update(bytes).digest('hex');
    const file = `${lock.module}.apworld`;
    mkdirSync(options.out, { recursive: true });
    writeFileSync(join(options.out, file), bytes);

    const result = { file: join(options.out, file), module: lock.module, sha256, size: bytes.length, commit: lock.commit, manifest };
    process.stdout.write(`${JSON.stringify(result)}\n`);
    if (process.env.GITHUB_OUTPUT) {
      appendFileSync(process.env.GITHUB_OUTPUT, `sha256=${sha256}\nsize=${bytes.length}\nfile=${result.file}\n`);
    }
  } finally {
    rmSync(scratch, { recursive: true, force: true });
  }
};

try {
  main();
} catch (error) {
  process.stderr.write(`build-apworld: ${error instanceof Error ? error.message : String(error)}\n`);
  process.exitCode = 1;
}
