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
// .apignore: the world's own .apignore is applied the way Archipelago 0.6.7's "Build APWorlds" component does
// (worlds/LauncherComponents.py): the patterns of data/GLOBAL.apignore (copied below) come first, the world's
// .apignore after them, the matching is pathspec 1.0.4's GitIgnoreSpec (gitignore syntax; a "!" pattern can bring
// back a file from an ignored folder; the last pattern that matches the file itself wins, a folder match only
// counts when no pattern matches the file), and the files that match are left out. That removes the .apignore file
// itself, /.gitignore and /.git too. Nothing about it depends on the machine, so the output stays reproducible.
//
// The builds manifest <module>.apworld.json is the "index" of the Archipelia client-kit (buildApworldIndex,
// serializeApworldIndex, packages/client-kit/src/index-manifest): game, module, worldVersion, appVersion,
// minimumAp, maximumAp (only when the world has one), and builds = one { archipelagoVersion, file, sha256, size,
// bundle } per Archipelago version, oldest first, with the kit's naming rule: file <module>-ap<version>.apworld,
// bundle <file>.sigstore.json. Like the kit's buildApworldSet, the script writes one apworld per build and
// <module>.apworld, a copy of the newest. Every copy has the same bytes (the world and archipelago.json do not
// differ between Archipelago versions), so one attestation of <module>.apworld covers them all. The manifest
// names the bundles and holds no digest of them, so it is complete here; the workflow only has to save each bundle
// under the name the manifest gives.
//
// Usage:
//   node tools/apworld/build-apworld.mjs [--out <dir>] [--lock <file>] [--source <worlds/oot_soh folder>] [--app-version <text>]
// Defaults: --out <repo>/build/archipelia-apworld, --lock tools/apworld/apworld.lock.json next to this file,
// --app-version dev (the release workflow passes the tag without its "v").
// Output: <out>/<module>.apworld, <out>/<module>-ap<version>.apworld for each build and <out>/<module>.apworld.json.
// The Archipelia release entry goes there too: archipelia.json (the kit's release manifest, direct: true, no
// playerFile), archipelia-thumbnail.png (or .webp) and archipelia-description.md, copied from --thumbnail and
// --description (defaults: release-assets/archipelia-thumbnail.png and archipelia-description.md). The thumbnail
// must be a square PNG or WebP of at most 1024 px and 1 MB, not animated; the description UTF-8 and at most 64 KB.
// On any problem the script exits 1, lists every problem and writes nothing.
// One JSON line goes to stdout: { file, module, sha256, size, commit, manifest, builds, files, manifestFile, ignored }.
// When GITHUB_OUTPUT is set, sha256, size, file and manifestFile are appended to it.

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
const APIGNORE_FILE = '.apignore';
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
  const options = { out: join(REPO_ROOT, 'build', 'archipelia-apworld'), lock: join(HERE, 'apworld.lock.json'), source: null, appVersion: 'dev',
    thumbnail: join(REPO_ROOT, 'release-assets', 'archipelia-thumbnail.png'), description: join(REPO_ROOT, 'release-assets', 'archipelia-description.md') };
  for (let index = 0; index < argv.length; index += 1) {
    const flag = argv[index];
    const value = argv[index + 1];
    if (flag === '--out' || flag === '--lock' || flag === '--source' || flag === '--thumbnail' || flag === '--description') {
      if (value === undefined) fail(`${flag} needs a value.`);
      options[flag.slice(2)] = resolve(value);
      index += 1;
    } else if (flag === '--app-version') {
      if (value === undefined || value.trim() === '') fail('--app-version needs a non-empty value.');
      options.appVersion = value.trim();
      index += 1;
    } else {
      fail(`Unknown argument "${flag}". Usage: build-apworld.mjs [--out <dir>] [--lock <file>] [--source <worlds/oot_soh folder>] [--app-version <text>] [--thumbnail <png|webp>] [--description <md>]`);
    }
  }
  return options;
};

// The release files of the Archipelia client-kit (release.constants.ts, inspectThumbnail, checkDescription).
const RELEASE_FORMAT = 1;
const KIT_VERSION = '0.3.0';
const THUMBNAIL_BASE_NAME = 'archipelia-thumbnail';
const DESCRIPTION_NAME = 'archipelia-description.md';
const RELEASE_MANIFEST_NAME = 'archipelia.json';
const MAX_RELEASE_MANIFEST_BYTES = 64 * 1024;
const MAX_THUMBNAIL_BYTES = 1024 * 1024;
const MAX_THUMBNAIL_SIDE = 1024;
const MAX_DESCRIPTION_BYTES = 64 * 1024;
const PNG_SIGNATURE = Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]);

// Returns { problems, extension }: the thumbnail's problems, found from its first bytes only (no decoder).
const inspectThumbnail = (bytes) => {
  const problems = [];
  let width = 0;
  let height = 0;
  let extension = null;
  if (bytes.length >= 24 && bytes.subarray(0, 8).equals(PNG_SIGNATURE) && bytes.toString('ascii', 12, 16) === 'IHDR') {
    extension = 'png';
    width = bytes.readUInt32BE(16);
    height = bytes.readUInt32BE(20);
  } else if (bytes.length >= 30 && bytes.toString('ascii', 0, 4) === 'RIFF' && bytes.toString('ascii', 8, 12) === 'WEBP') {
    extension = 'webp';
    const kind = bytes.toString('ascii', 12, 16);
    if (kind === 'VP8X') {
      width = 1 + bytes.readUIntLE(24, 3);
      height = 1 + bytes.readUIntLE(27, 3);
      if (bytes[20] & 0x02) problems.push('the thumbnail is an animated WebP.');
    } else if (kind === 'VP8L') {
      const bits = bytes.readUInt32LE(21);
      width = 1 + (bits & 0x3fff);
      height = 1 + ((bits >>> 14) & 0x3fff);
    } else if (kind === 'VP8 ') {
      width = bytes.readUInt16LE(26) & 0x3fff;
      height = bytes.readUInt16LE(28) & 0x3fff;
    } else {
      problems.push('the thumbnail is a WebP of an unknown kind.');
    }
  } else {
    problems.push('the thumbnail is neither a PNG nor a WebP.');
  }
  if (width > 0) {
    if (width !== height) problems.push(`the thumbnail must be square, it is ${width}x${height}.`);
    if (width > MAX_THUMBNAIL_SIDE || height > MAX_THUMBNAIL_SIDE) problems.push(`the thumbnail is ${width}x${height}, above ${MAX_THUMBNAIL_SIDE}x${MAX_THUMBNAIL_SIDE}.`);
  }
  if (bytes.length > MAX_THUMBNAIL_BYTES) problems.push(`the thumbnail is ${bytes.length} bytes, above ${MAX_THUMBNAIL_BYTES}.`);
  return { problems, extension };
};

const inspectDescription = (bytes) => {
  const problems = [];
  if (bytes.length > MAX_DESCRIPTION_BYTES) problems.push(`the description is ${bytes.length} bytes, above ${MAX_DESCRIPTION_BYTES}.`);
  try {
    new TextDecoder('utf-8', { fatal: true }).decode(bytes);
  } catch {
    problems.push('the description is not valid UTF-8.');
  }
  return problems;
};

// Reads and checks the thumbnail and the description. Every problem is collected; nothing is written here.
const prepareReleaseFiles = (options) => {
  const problems = [];
  const read = (path, label) => {
    if (!existsSync(path)) {
      problems.push(`${label} file ${path} does not exist.`);
      return null;
    }
    return readFileSync(path);
  };
  const thumbnail = read(options.thumbnail, 'thumbnail');
  const description = read(options.description, 'description');
  let thumbnailName = THUMBNAIL_BASE_NAME;
  if (thumbnail !== null) {
    const inspected = inspectThumbnail(thumbnail);
    problems.push(...inspected.problems);
    if (inspected.extension !== null) thumbnailName = `${THUMBNAIL_BASE_NAME}.${inspected.extension}`;
  }
  if (description !== null) problems.push(...inspectDescription(description));
  if (problems.length > 0) fail(`The release files are refused:\n${problems.map((problem) => `  - ${problem}`).join('\n')}`);
  return { thumbnail, thumbnailName, description };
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
  // The Archipelago versions to list as builds. Default: the minimum, the one version the world was written against.
  const versions = lock.archipelagoVersions ?? [lock.minimumApVersion];
  if (!Array.isArray(versions) || versions.length === 0 || !versions.every((version) => typeof version === 'string' && AP_VERSION.test(version))) {
    fail(`${lockPath}: "archipelagoVersions" must be a non-empty list of versions like 0.6.7.`);
  }
  if (new Set(versions).size !== versions.length) fail(`${lockPath}: "archipelagoVersions" names a version twice.`);
  const archipelagoVersions = [...versions].sort(compareApVersions);
  if (compareApVersions(archipelagoVersions[0], lock.minimumApVersion) < 0) {
    fail(`${lockPath}: "archipelagoVersions" lists ${archipelagoVersions[0]}, below the world's minimumApVersion ${lock.minimumApVersion}.`);
  }
  return { ...lock, module, archipelagoVersions };
};

const compareApVersions = (a, b) => {
  const left = a.split('.').map(Number);
  const right = b.split('.').map(Number);
  for (let index = 0; index < 3; index += 1) {
    if (left[index] !== right[index]) return left[index] < right[index] ? -1 : 1;
  }
  return 0;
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

// ---- .apignore: a port of pathspec 1.0.4's GitIgnoreSpec, as Archipelago 0.6.7 uses it ----

// Archipelago 0.6.7 data/GLOBAL.apignore, patterns only. Applied before the world's own .apignore.
const GLOBAL_APIGNORE = ['__MACOSX', '.DS_Store', '__pycache__', '/archipelago.json', '/.apignore', '/.git', '/.gitignore'];

const DIR_MARK = '(?<ps_d>/)';
const regexEscape = (char) => char.replace(/[\\^$.*+?()[\]{}|-]/g, '\\$&');

// One path segment glob to a regular expression (pathspec _GitIgnoreBasePattern._translate_segment_glob).
const translateSegmentGlob = (pattern) => {
  let escaped = false;
  let regex = '';
  let index = 0;
  const end = pattern.length;
  while (index < end) {
    const char = pattern[index];
    index += 1;
    if (escaped) {
      escaped = false;
      regex += regexEscape(char);
    } else if (char === '\\') {
      escaped = true;
    } else if (char === '*') {
      regex += '[^/]*';
    } else if (char === '?') {
      regex += '[^/]';
    } else if (char === '[') {
      let close = index;
      if (close < end && (pattern[close] === '!' || pattern[close] === '^')) close += 1;
      if (close < end && pattern[close] === ']') close += 1;
      while (close < end && pattern[close] !== ']') close += 1;
      if (close < end) {
        close += 1;
        let expression = '[';
        if (pattern[index] === '!' || pattern[index] === '^') {
          expression += '^';
          index += 1;
        }
        let body = pattern.slice(index, close).replaceAll('\\', '\\\\');
        // A "]" first in a Python bracket expression is a literal; in JavaScript it would close an empty set.
        if (body.startsWith(']')) body = `\\${body}`;
        regex += expression + body;
        index = close;
      } else {
        regex += '\\[';
      }
    } else {
      regex += regexEscape(char);
    }
  }
  if (escaped) throw new Error('Escape character found with no next character to escape');
  return regex;
};

// pathspec GitIgnoreSpecPattern.__normalize_segments: returns [segments, regex override].
const normalizeSegments = (isDirPattern, segments) => {
  if (segments[0] === '') {
    segments.shift();
  } else if (segments.length === 1 || (segments.length === 2 && segments[1] === '')) {
    if (segments[0] !== '**') segments.unshift('**');
  }
  if (segments.length === 0) throw new Error('Pattern normalized to nothing');
  if (segments[segments.length - 1] === '') segments[segments.length - 1] = '**';
  for (let index = segments.length - 1; index > 0; index -= 1) {
    if (segments[index - 1] === '**' && segments[index] === '**') segments.splice(index, 1);
  }
  if (segments.length === 1 && segments[0] === '**') return [null, isDirPattern ? DIR_MARK : '.'];
  if (segments.length === 2 && segments[0] === '**' && segments[1] === '*') return [null, '.'];
  if (segments.length === 3 && segments[0] === '**' && segments[1] === '*' && segments[2] === '**') return [null, isDirPattern ? DIR_MARK : '/'];
  return [segments, null];
};

// pathspec GitIgnoreSpecPattern.__translate_segments.
const translateSegments = (isDirPattern, segments) => {
  let regex = '';
  let needSlash = false;
  const last = segments.length - 1;
  segments.forEach((segment, index) => {
    if (segment === '**') {
      if (index === 0) regex += '^(?:.+/)?';
      else if (index < last) {
        regex += '(?:/.+)?';
        needSlash = true;
      } else regex += isDirPattern ? DIR_MARK : '/';
      return;
    }
    if (index === 0) regex += '^';
    if (needSlash) regex += '/';
    regex += segment === '*' ? '[^/]+' : translateSegmentGlob(segment);
    if (index === last) regex += `(?:${DIR_MARK}|$)`;
    needSlash = true;
  });
  return regex;
};

// One .apignore line: { include: true (ignore matching files) | false ("!" pattern) | null (blank, comment), regex }.
const compilePattern = (line) => {
  let pattern = line.endsWith('\\ ') ? line : line.replace(/\s+$/u, '');
  if (pattern === '' || pattern.startsWith('#') || pattern === '/') return { include: null, regex: null };
  let include = true;
  if (pattern.startsWith('!')) {
    include = false;
    pattern = pattern.slice(1);
  }
  const segments = pattern.split('/');
  const isDirPattern = segments[segments.length - 1] === '';
  try {
    const [normalized, override] = normalizeSegments(isDirPattern, segments);
    return { include, regex: new RegExp(override ?? translateSegments(isDirPattern, normalized)) };
  } catch (error) {
    return fail(`Invalid .apignore pattern ${JSON.stringify(line)}: ${error instanceof Error ? error.message : String(error)}`);
  }
};

const compileApignore = (lines) => lines.map(compilePattern).filter((pattern) => pattern.include !== null);

// pathspec SimpleGiBackend.match_file, patterns checked last to first: the last pattern that matches the file path
// itself (priority 2) wins; failing that, the last pattern that only matched a folder above it (priority 1).
const isIgnored = (patterns, path) => {
  let ignored = false;
  let priority = 0;
  for (let index = patterns.length - 1; index >= 0; index -= 1) {
    const match = patterns[index].regex.exec(path);
    if (match === null) continue;
    const found = match.groups?.ps_d ? 1 : 2;
    if (found > priority) {
      ignored = patterns[index].include;
      priority = found;
    }
    if (found === 2) break;
  }
  return ignored;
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
  const releaseFiles = prepareReleaseFiles(options); // refuses before anything is written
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

    // Archipelago's global patterns, then the world's own .apignore (read as text, one pattern per line).
    const localLines = world.files.includes(APIGNORE_FILE)
      ? readFileSync(join(world.dir, APIGNORE_FILE), 'utf8').split(/\r\n|\r|\n/)
      : [];
    const ignores = compileApignore([...GLOBAL_APIGNORE, ...localLines]);

    let upstream = null;
    const entries = [];
    const ignored = [];
    for (const relative of world.files) {
      if (skipped(relative)) continue;
      const bytes = readFileSync(join(world.dir, ...relative.split('/')));
      if (relative === MANIFEST_FILE) {
        upstream = JSON.parse(bytes.toString('utf8'));
        continue; // replaced by the manifest written below
      }
      if (isIgnored(ignores, relative)) {
        ignored.push(relative);
        continue;
      }
      entries.push({ path: `${lock.module}/${relative}`, bytes: normalizeLineEndings(relative, bytes) });
    }
    ignored.sort(compareByCodeUnit);
    process.stderr.write(`build-apworld: ${APIGNORE_FILE} ${localLines.length > 0 ? 'applied' : 'not present'}; ${ignored.length} file(s) left out${ignored.length > 0 ? `: ${ignored.join(', ')}` : ''}\n`);

    // The manifest's game must be the game the world registers, or Archipelago would load it under another name.
    const quoted = [`"${lock.game}"`, `'${lock.game}'`];
    const registers = entries.some(({ path, bytes }) => path.endsWith('.py') && quoted.some((text) => bytes.toString('utf8').includes(text)));
    if (!registers) fail(`No .py file of ${lock.module} contains the game name "${lock.game}". Check "game" in apworld.lock.json.`);

    const manifest = manifestFor(lock, upstream);
    entries.push({ path: `${lock.module}/${MANIFEST_FILE}`, bytes: Buffer.from(`${JSON.stringify(manifest, null, 2)}\n`, 'utf8') });

    const bytes = zipStored(entries);
    const sha256 = createHash('sha256').update(bytes).digest('hex');
    const size = bytes.length;
    const latest = `${lock.module}.apworld`;
    const manifestName = `${latest}.json`;

    // The client-kit's apworld index (buildApworldIndex), oldest build first. The key order is the kit's.
    const builds = lock.archipelagoVersions.map((archipelagoVersion) => {
      const file = `${lock.module}-ap${archipelagoVersion}.apworld`;
      return { archipelagoVersion, file, sha256, size, bundle: `${file}.sigstore.json` };
    });
    const buildsManifest = {
      game: lock.game,
      module: lock.module,
      worldVersion: lock.worldVersion,
      appVersion: options.appVersion,
      minimumAp: lock.minimumApVersion,
      builds,
    };

    // The release manifest of the client-kit (buildReleaseManifest, serializeReleaseManifest), in the kit's key order.
    // playerFile is left out: the world's YAML has no pre_rolled block, so the default "options" applies.
    const releaseManifest = {
      format: RELEASE_FORMAT,
      game: lock.game,
      module: lock.module,
      worldVersion: lock.worldVersion,
      minimumAp: lock.minimumApVersion,
      ...(lock.maximumApVersion ? { maximumAp: lock.maximumApVersion } : {}),
      direct: true,
      kit: KIT_VERSION,
      appVersion: options.appVersion,
      builds,
    };
    const releaseManifestText = `${JSON.stringify(releaseManifest, null, 2)}\n`;
    if (Buffer.byteLength(releaseManifestText) > MAX_RELEASE_MANIFEST_BYTES) fail(`${RELEASE_MANIFEST_NAME} is above ${MAX_RELEASE_MANIFEST_BYTES} bytes.`);

    mkdirSync(options.out, { recursive: true });
    writeFileSync(join(options.out, RELEASE_MANIFEST_NAME), releaseManifestText, 'utf8');
    writeFileSync(join(options.out, releaseFiles.thumbnailName), releaseFiles.thumbnail);
    writeFileSync(join(options.out, DESCRIPTION_NAME), releaseFiles.description);
    const files = [latest, ...builds.map((build) => build.file)];
    for (const name of files) writeFileSync(join(options.out, name), bytes);
    writeFileSync(join(options.out, manifestName), `${JSON.stringify(buildsManifest, null, 2)}\n`, 'utf8');

    const result = {
      file: join(options.out, latest),
      module: lock.module,
      sha256,
      size,
      commit: lock.commit,
      manifest,
      builds,
      files: [...files, manifestName, RELEASE_MANIFEST_NAME, releaseFiles.thumbnailName, DESCRIPTION_NAME].map((name) => join(options.out, name)),
      releaseManifest,
      manifestFile: join(options.out, manifestName),
      ignored,
    };
    process.stdout.write(`${JSON.stringify(result)}\n`);
    if (process.env.GITHUB_OUTPUT) {
      appendFileSync(process.env.GITHUB_OUTPUT, `sha256=${sha256}\nsize=${size}\nfile=${result.file}\nmanifestFile=${result.manifestFile}\n`);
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
