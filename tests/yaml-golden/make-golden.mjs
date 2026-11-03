#!/usr/bin/env node
// Writes the golden player YAML files that golden_check.cpp compares the C++ writer against. Every golden is what
// the Archipelia client-kit's own buildPlayerYaml produces for a fixture, so the C++ port can be diffed byte for byte.
//
// Needs Node 24 and a built client-kit (run its build first so that <client-kit>/dist/index.js exists).
//
//   node make-golden.mjs <client-kit dir> [--options <options.json>] [--meta <options.meta.json>]
//                        [--fixtures <dir>] [--out <dir>]
//
//   <client-kit dir>   the package folder, e.g. X:/archipelia/packages/client-kit (required)
//   --options          default schema/options.json next to this script
//   --meta             default schema/options.meta.json (only the presets are read)
//   --fixtures         default fixtures/ : one <name>.json per value set
//   --out              default golden/   : one <name>.yaml per fixture
//
// A fixture is { slot, game, description?, preset?, values }. Its options are built the way OptionValues does:
// the schema defaults, then the preset (keys that are rows of the schema), then "values".
import { mkdirSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));

const readArgs = (argv) => {
  const args = { kit: undefined, options: join(here, 'schema', 'options.json'), meta: join(here, 'schema', 'options.meta.json'), fixtures: join(here, 'fixtures'), out: join(here, 'golden') };
  for (let index = 0; index < argv.length; index += 1) {
    const arg = argv[index];
    if (arg.startsWith('--')) {
      const name = arg.slice(2);
      if (!(name in args) || name === 'kit' || argv[index + 1] === undefined) throw new Error(`Unknown or incomplete option ${arg}.`);
      args[name] = resolve(argv[index + 1]);
      index += 1;
    } else if (args.kit === undefined) {
      args.kit = resolve(arg);
    } else {
      throw new Error(`Unexpected argument ${arg}.`);
    }
  }
  if (args.kit === undefined) throw new Error('Usage: node make-golden.mjs <client-kit dir> [--options f] [--meta f] [--fixtures dir] [--out dir]');
  return args;
};

const readJson = (path) => JSON.parse(readFileSync(path, 'utf8'));

const optionsOf = (schema, meta, fixture) => {
  const options = {};
  for (const row of schema) if ('default' in row) options[row.key] = row.default;
  if (fixture.preset !== undefined) {
    const preset = meta.presets?.[fixture.preset];
    if (preset === undefined) throw new Error(`The preset "${fixture.preset}" is not in the meta file.`);
    for (const [key, value] of Object.entries(preset)) if (schema.some((row) => row.key === key)) options[key] = value;
  }
  return Object.assign(options, fixture.values ?? {});
};

const main = async () => {
  const args = readArgs(process.argv.slice(2));
  const { buildPlayerYaml, parseOptionSchema } = await import(pathToFileURL(join(args.kit, 'dist', 'index.js')).href);
  const schema = parseOptionSchema(readJson(args.options));
  const meta = readJson(args.meta);
  mkdirSync(args.out, { recursive: true });
  const names = readdirSync(args.fixtures).filter((file) => file.endsWith('.json')).sort();
  for (const file of names) {
    const fixture = readJson(join(args.fixtures, file));
    const text = buildPlayerYaml({
      game: fixture.game,
      slotName: fixture.slot,
      description: fixture.description,
      schema,
      options: optionsOf(schema, meta, fixture),
    });
    const target = join(args.out, `${file.slice(0, -'.json'.length)}.yaml`);
    writeFileSync(target, text, 'utf8');
    process.stdout.write(`${target}\n`);
  }
};

main().catch((error) => {
  process.stderr.write(`${error instanceof Error ? error.message : String(error)}\n`);
  process.exitCode = 1;
});
