#!/usr/bin/env node
// Makes release-assets/archipelia-thumbnail.png from release-assets/ocarina-of-time.svg (16x16 <rect> pixel art),
// scaled nearest-neighbour by 32 to a 512x512 RGBA PNG with a transparent background. No dependencies (node:zlib).
//
// Usage: node tools/apworld/make-thumbnail.mjs [--svg <file>] [--out <png>]

import { readFileSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { deflateSync } from 'node:zlib';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..');
const GRID = 16;
const SCALE = 32;
const SIZE = GRID * SCALE;

const attribute = (tag, name) => {
  const match = new RegExp(`\\s${name}="([^"]*)"`).exec(tag);
  return match === null ? null : match[1];
};

const parseColor = (text) => {
  const hex = /^#([0-9a-fA-F]{3}|[0-9a-fA-F]{6})$/.exec(text ?? '');
  if (hex === null) throw new Error(`Unsupported fill "${text}"; use #rgb or #rrggbb.`);
  const digits = hex[1].length === 3 ? [...hex[1]].map((c) => c + c).join('') : hex[1];
  return [0, 2, 4].map((offset) => parseInt(digits.slice(offset, offset + 2), 16));
};

const crcTable = Array.from({ length: 256 }, (_, n) => {
  let c = n;
  for (let k = 0; k < 8; k += 1) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
  return c >>> 0;
});
const crc32 = (buffer) => {
  let c = 0xffffffff;
  for (const byte of buffer) c = crcTable[(c ^ byte) & 0xff] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
};
const chunk = (type, data) => {
  const body = Buffer.concat([Buffer.from(type, 'ascii'), data]);
  const out = Buffer.alloc(8 + data.length + 4);
  out.writeUInt32BE(data.length, 0);
  body.copy(out, 4);
  out.writeUInt32BE(crc32(body), 8 + data.length);
  return out;
};

const render = (svg) => {
  const pixels = Buffer.alloc(GRID * GRID * 4); // transparent
  for (const [tag] of svg.matchAll(/<rect\b[^>]*>/g)) {
    const x = Number(attribute(tag, 'x') ?? 0);
    const y = Number(attribute(tag, 'y') ?? 0);
    const width = Number(attribute(tag, 'width') ?? 1);
    const height = Number(attribute(tag, 'height') ?? 1);
    const [r, g, b] = parseColor(attribute(tag, 'fill'));
    const alpha = Math.round(255 * Number(attribute(tag, 'fill-opacity') ?? 1) * Number(attribute(tag, 'opacity') ?? 1));
    for (let row = y; row < y + height; row += 1) {
      for (let col = x; col < x + width; col += 1) {
        if (col < 0 || row < 0 || col >= GRID || row >= GRID) continue;
        pixels.set([r, g, b, alpha], (row * GRID + col) * 4); // a later rect replaces an earlier one
      }
    }
  }
  const stride = SIZE * 4;
  const raw = Buffer.alloc((stride + 1) * SIZE);
  for (let row = 0; row < SIZE; row += 1) {
    const line = row * (stride + 1);
    raw[line] = 0; // filter: none
    for (let col = 0; col < SIZE; col += 1) {
      const source = (Math.floor(row / SCALE) * GRID + Math.floor(col / SCALE)) * 4;
      pixels.copy(raw, line + 1 + col * 4, source, source + 4);
    }
  }
  const header = Buffer.alloc(13);
  header.writeUInt32BE(SIZE, 0);
  header.writeUInt32BE(SIZE, 4);
  header.set([8, 6, 0, 0, 0], 8); // 8-bit RGBA
  return Buffer.concat([
    Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]),
    chunk('IHDR', header),
    chunk('IDAT', deflateSync(raw, { level: 9 })),
    chunk('IEND', Buffer.alloc(0)),
  ]);
};

const args = process.argv.slice(2);
const option = (flag, fallback) => (args.includes(flag) ? resolve(args[args.indexOf(flag) + 1]) : fallback);
const svgPath = option('--svg', join(ROOT, 'release-assets', 'ocarina-of-time.svg'));
const outPath = option('--out', join(ROOT, 'release-assets', 'archipelia-thumbnail.png'));
writeFileSync(outPath, render(readFileSync(svgPath, 'utf8')));
process.stdout.write(`make-thumbnail: wrote ${outPath}\n`);
