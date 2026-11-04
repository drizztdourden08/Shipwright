// Tests of the Archipelia release entry that build-apworld.mjs writes. Run: node --test tools/apworld/build-apworld.test.mjs
// Builds from a tiny fake world (--source), so no network or git is needed.

import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { after, before, test } from 'node:test';
import { fileURLToPath } from 'node:url';
import { deflateSync } from 'node:zlib';

const HERE = dirname(fileURLToPath(import.meta.url));
const SCRIPT = join(HERE, 'build-apworld.mjs');
const ASSETS = resolve(HERE, '..', '..', 'release-assets');
const lock = JSON.parse(readFileSync(join(HERE, 'apworld.lock.json'), 'utf8'));

let root;
let source;

// A minimal PNG of the given size (solid transparent), good enough for the header checks and for a real decoder.
const png = (width, height) => {
  const crc = (buffer) => {
    let c = 0xffffffff;
    for (const byte of buffer) {
      c ^= byte;
      for (let k = 0; k < 8; k += 1) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    }
    return (c ^ 0xffffffff) >>> 0;
  };
  const chunk = (type, data) => {
    const body = Buffer.concat([Buffer.from(type, 'ascii'), data]);
    const out = Buffer.alloc(8 + data.length + 4);
    out.writeUInt32BE(data.length, 0);
    body.copy(out, 4);
    out.writeUInt32BE(crc(body), 8 + data.length);
    return out;
  };
  const header = Buffer.alloc(13);
  header.writeUInt32BE(width, 0);
  header.writeUInt32BE(height, 4);
  header.set([8, 6, 0, 0, 0], 8);
  const raw = Buffer.alloc((width * 4 + 1) * height);
  return Buffer.concat([
    Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]),
    chunk('IHDR', header),
    chunk('IDAT', deflateSync(raw)),
    chunk('IEND', Buffer.alloc(0)),
  ]);
};

const build = (out, extra = []) =>
  spawnSync(process.execPath, [SCRIPT, '--source', source, '--out', out, '--app-version', '9.9.9', ...extra], { encoding: 'utf8' });

before(() => {
  root = mkdtempSync(join(tmpdir(), 'build-apworld-test-'));
  source = join(root, 'oot_soh');
  mkdirSync(source);
  writeFileSync(join(source, '__init__.py'), `class World:\n    game = "${lock.game}"\n`);
});

after(() => rmSync(root, { recursive: true, force: true }));

test('writes archipelia.json, the thumbnail and the description', () => {
  const out = join(root, 'ok');
  const result = build(out);
  assert.equal(result.status, 0, result.stderr);

  const text = readFileSync(join(out, 'archipelia.json'), 'utf8');
  assert.ok(text.endsWith('\n'));
  assert.ok(text.includes('\n  "format": 1'), 'two-space indent');
  const manifest = JSON.parse(text);
  assert.deepEqual(Object.keys(manifest), ['format', 'game', 'module', 'worldVersion', 'minimumAp', 'direct', 'kit', 'appVersion', 'builds']);
  assert.equal(manifest.format, 1);
  assert.equal(manifest.game, lock.game);
  assert.equal(manifest.module, 'oot_soh');
  assert.equal(manifest.worldVersion, lock.worldVersion);
  assert.equal(manifest.minimumAp, lock.minimumApVersion);
  assert.equal(manifest.direct, true);
  assert.equal(manifest.kit, '0.3.0');
  assert.equal(manifest.appVersion, '9.9.9');
  assert.ok(!('playerFile' in manifest));
  assert.deepEqual(manifest.builds, JSON.parse(readFileSync(join(out, 'oot_soh.apworld.json'), 'utf8')).builds);
  for (const build of manifest.builds) {
    assert.deepEqual(Object.keys(build), ['archipelagoVersion', 'file', 'sha256', 'size', 'bundle']);
    const bytes = readFileSync(join(out, build.file));
    assert.equal(build.sha256, createHash('sha256').update(bytes).digest('hex'));
    assert.equal(build.size, bytes.length);
  }

  assert.deepEqual(readFileSync(join(out, 'archipelia-thumbnail.png')), readFileSync(join(ASSETS, 'archipelia-thumbnail.png')));
  assert.deepEqual(readFileSync(join(out, 'archipelia-description.md')), readFileSync(join(ASSETS, 'archipelia-description.md')));
});

test('refuses a non-square or oversized thumbnail and writes nothing', () => {
  for (const [name, bytes, message] of [
    ['wide', png(64, 32), /square/],
    ['huge', png(2048, 2048), /above 1024/],
    ['notimage', Buffer.from('not an image'), /neither a PNG nor a WebP/],
  ]) {
    const thumbnail = join(root, `${name}.png`);
    writeFileSync(thumbnail, bytes);
    const out = join(root, `out-${name}`);
    const result = build(out, ['--thumbnail', thumbnail]);
    assert.equal(result.status, 1, name);
    assert.match(result.stderr, message, name);
    assert.ok(!existsSync(out) || readdirSync(out).length === 0, `${name}: nothing written`);
  }
});

test('refuses an oversized description and lists every problem', () => {
  const description = join(root, 'big.md');
  writeFileSync(description, 'x'.repeat(65 * 1024));
  const thumbnail = join(root, 'wide2.png');
  writeFileSync(thumbnail, png(64, 32));
  const out = join(root, 'out-big');
  const result = build(out, ['--thumbnail', thumbnail, '--description', description]);
  assert.equal(result.status, 1);
  assert.match(result.stderr, /square/);
  assert.match(result.stderr, /description is 66560 bytes/);
  assert.ok(!existsSync(out));
});
