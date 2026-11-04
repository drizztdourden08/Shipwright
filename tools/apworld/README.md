# tools/apworld

`export-schema.py` turns the options of the `oot_soh` apworld into the `options.json` that the
Archipelia client-kit reads (`parseOptionSchema`), so SoH can draw its options screen from it and
build the player YAML.

## Pinned apworld

`apworld.lock.json` pins what the script was written against: repo `HarbourMasters/Archipelago-SoH`,
branch `oot-soh`, folder `worlds/oot_soh`, commit `7bd37c77ed3eb1939a694df4d8c191a17fef84ff`, world
version 1.4.2, minimum Archipelago 0.6.7, and `archipelagoVersions` (optional, default
`[minimumApVersion]`): the Archipelago versions listed as builds in the builds manifest (see below).
The script does not fetch anything; check that commit out
(a sparse checkout of `worlds/oot_soh` is enough) and pass its folder. Pass `--lock` to get a warning
when the folder's `archipelago.json` version differs from the pin.

## Run

Python 3.12 with Archipelago 0.6.7 (the engine bundle at
`tooling/engine-bundle/dist/ap-0.6.7_py-3.12.14_win32-x64` of the Archipelia repo ships one; its
`ap` folder is the AP root). Standard library only.

```
python tools/apworld/export-schema.py \
  --ap-root <Archipelago root, the folder with Options.py> \
  --apworld <checkout>/worlds/oot_soh \
  --out <output folder> \
  [--lock tools/apworld/apworld.lock.json] [--game "Ship of Harkinian"]
```

Importing Archipelago's `worlds` package loads the worlds bundled with that root and may create a
`custom_worlds` folder in the current directory; run it from a scratch folder.

## Output

- `options.json`: the flat row list of the client-kit format (`key`, `type`, `displayName`,
  `description`, `default`, `choices`, `numeric`, `range`), in the world's display order (group
  by group).
- `options.meta.json`: what that format has no place for: `groups` (the world's option groups, in
  order, with `startCollapsed`), `presets` (values encoded like `options.json`: toggles as
  booleans, choices as their names), `game`, `worldVersion`, `minimumApVersion`.
- stderr: one JSON document with `exported`, `skipped` (option, AP type, reason) and `notes`
  (lossy mappings, aliases, common options the kit already knows).

## Mapping

| Archipelago | client-kit row |
| --- | --- |
| Toggle, DefaultOnToggle | `toggle` (default as boolean) |
| Choice (aliases not listed) | `choice`, `choices` = `{ value: name, id }`, `numeric: false` |
| TextChoice, PlandoBosses | `choice` (free text not expressible, noted) |
| Range | `range` `{ min, max }` |
| NamedRange | `range`, widened to include the special values, which are named in the description |
| FreeText | `text` |
| OptionDict, OptionCounter, ItemDict | `dict` (`valid_keys` not expressible, noted) |
| OptionSet, ItemSet, LocationSet, OptionList | skipped: the kit has no list row |
| PlandoConnections, PlandoItems, PlandoTexts, ItemLinks, other types | skipped |
| Options with `Visibility.none` | skipped |
| Archipelago's common options (`accessibility`, `start_inventory_from_pool`, ...) | left out: the kit passes them without a row |

## Building oot_soh.apworld

`build-apworld.mjs` builds the apworld from the pinned source, the same way for everyone. Node 20 or
newer and git, no npm install:

```
node tools/apworld/build-apworld.mjs [--out build/archipelia-apworld] [--lock tools/apworld/apworld.lock.json] [--source <worlds/oot_soh folder>] [--app-version <text>]
```

It fetches only `worlds/oot_soh` at the commit in `apworld.lock.json` (shallow, sparse, partial git
fetch; it checks that `HEAD` is the pinned commit), applies the world's `.apignore`, adds
`archipelago.json`, and writes `<out>/oot_soh.apworld`, one `oot_soh-ap<version>.apworld` copy per
build and the builds manifest `oot_soh.apworld.json`. One JSON line on stdout gives `file`, `sha256`,
`size`, `commit`, the `manifest`, the `builds`, `files`, `manifestFile` and the `ignored` files.
`--source` packs a folder you already have (it must be at the pinned commit when it is a git
checkout). `--app-version` is the client version written to the builds manifest (default `dev`; the
release workflow passes the tag without its `v`). The default `--out` is
`build/archipelia-apworld`, which git ignores and CMake reads.

The script has the same shape as the Archipelia client-kit's `buildApworld` (one `oot_soh/` folder, the
manifest inside it, sorted entries, 1980-01-01 timestamps, mode 0644, no folder entries, LF line
endings in text files), but it has no dependency, so the `archipelia-kit` CLI (a GitHub Packages
install that needs a token) is not needed. One difference: entries are stored, not deflated, because
Node's zlib output can change between Node builds, while the kit gets a stable deflate from fflate. The
same commit gives the same bytes and the same sha256 anywhere.
### archipelago.json

| Field | Value | Source |
| --- | --- | --- |
| `game` | `Ship of Harkinian` | lock `game`; the script refuses a world whose `.py` files never name it |
| `world_version` | `1.4.2` | lock `worldVersion` (`major.minor.build`) |
| `minimum_ap_version` | `0.6.7` | lock `minimumApVersion` |
| `authors` | upstream's list | only when the upstream manifest has one |
| `version` | `7` | `container_version` of Archipelago 0.6.7 (`worlds/Files.py`) |
| `compatible_version` | `7` | the same; AP refuses a file whose value is above its own container version |

`maximum_ap_version` is left out: the lobby requires its Archipelago version to be inside the range,
and the world has no known upper bound. If the upstream folder has its own `archipelago.json`, it is
replaced; the script stops when its `game`, `world_version` or `minimum_ap_version` disagree with the
lock (the lock and the source drifted apart). To change the pin, edit the lock (commit and version) and
re-run `export-schema.py`.

### .apignore

The world may have an `.apignore` (gitignore syntax) listing files to leave out. The script applies it the
way Archipelago 0.6.7's "Build APWorlds" component does (`worlds/LauncherComponents.py`,
`Utils.read_apignore`), which uses `pathspec` 1.0.4 `GitIgnoreSpec`:

- The patterns of Archipelago's `data/GLOBAL.apignore` come first, the world's `.apignore` after them:
  `__MACOSX`, `.DS_Store`, `__pycache__`, `/archipelago.json`, `/.apignore`, `/.git`, `/.gitignore`. So the
  `.apignore` file itself, `.gitignore` and `.git` are not packed, and neither is the upstream
  `archipelago.json` (the script writes its own). A world pattern can bring one back with `!`.
- Matching is gitignore matching on the path relative to the world folder: `#` comments, blank lines,
  trailing spaces dropped (unless escaped with `\ `), `!` negation, a leading `/` anchors to the root, a
  pattern without a slash matches at any depth, a trailing `/` matches folders only, `*`, `?`, `[...]` and
  `**`.
- The last pattern that matches the file itself wins. A pattern that only matches a folder above the file
  counts only when nothing matches the file, so `scripts/` then `!scripts/needed.py` keeps `needed.py`
  (as Archipelago does, unlike plain git).
- A pattern that cannot be compiled stops the build, as it stops Archipelago's.

The script is a port of that matcher, with no dependency. It also keeps leaving out `Thumbs.db`, `*.pyc` and
`*.pyo` as before (they are never tracked, so this does not change a build). stderr lists the files left
out, and `ignored` in the stdout line holds them.

### Builds manifest oot_soh.apworld.json

The release carries the builds manifest of the Archipelia client-kit (`buildApworldIndex`,
`serializeApworldIndex`; the registry entry of a game with `"kind": "builds"` points at it by name). The
script writes it with the same fields, key order, 2-space indent and trailing newline as the kit, and the
naming rule the kit's `parseApworldIndex` checks:

```json
{
  "game": "Ship of Harkinian",
  "module": "oot_soh",
  "worldVersion": "1.4.2",
  "appVersion": "1.0.0",
  "minimumAp": "0.6.7",
  "builds": [
    {
      "archipelagoVersion": "0.6.7",
      "file": "oot_soh-ap0.6.7.apworld",
      "sha256": "<64 lowercase hex, the sha256 of the apworld>",
      "size": 123456,
      "bundle": "oot_soh-ap0.6.7.apworld.sigstore.json"
    }
  ]
}
```

| Field | Value |
| --- | --- |
| `game`, `worldVersion` | lock `game`, `worldVersion` |
| `module` | the last part of the lock `path` (`oot_soh`) |
| `appVersion` | `--app-version` (the release tag without its `v`) |
| `minimumAp` | lock `minimumApVersion`; `maximumAp` is left out, like in `archipelago.json` |
| `builds` | one per lock `archipelagoVersions`, oldest first; `file` is `oot_soh-ap<version>.apworld`, `bundle` is `<file>.sigstore.json` |
| `sha256`, `size` | of the apworld; every build has the same bytes, since the world does not change between Archipelago versions |

Like the kit's `buildApworldSet`, the script writes each `file` and `oot_soh.apworld`, a copy of the newest
build. The manifest only names the bundles, it holds no digest of them, so it is complete when the script
finishes. The script also writes `archipelia.json`, the kit's release manifest (see "Release entry" below).

### Release entry

A release is listed in Archipelia (with an Ocarina of Time thumbnail) by three files, the kit's standard names:

| File | Source |
| --- | --- |
| `archipelia.json` | written by `build-apworld.mjs`: the builds index fields plus `format: 1`, `direct: true` and `kit: "0.3.0"`, in the kit's key order; `playerFile` is left out because the world's YAML has no `pre_rolled` block, so the default `options` applies; at most 64 KB |
| `archipelia-thumbnail.png` | `--thumbnail`, default `release-assets/archipelia-thumbnail.png` (512x512, made from `release-assets/ocarina-of-time.svg` by `node tools/apworld/make-thumbnail.mjs`); a square PNG or WebP, at most 1024 px and 1 MB, not an animated WebP |
| `archipelia-description.md` | `--description`, default `release-assets/archipelia-description.md`; UTF-8, at most 64 KB |

The script checks the thumbnail and the description the way the kit does; on any problem it exits 1, lists every
problem and writes nothing. The workflow attests `archipelia.json` as well and saves its bundle as
`archipelia.json.sigstore.json`. Archipelia reads only the newest stable release, so the workflow marks a release
a prerelease only when the tag contains a `-` (for example `v0.2.0-rc.1`).

The repository also needs the GitHub topics `archipelia-world` and `archipelia-direct`; they are set at the daily
sync, not by the build.

Test: `node --test tools/apworld/build-apworld.test.mjs`.

### Release and attestation

The `build-apworld` job of `.github/workflows/release.yml` runs the script (with the tag as
`--app-version`), attests `oot_soh.apworld` with `actions/attest-build-provenance@v3` (a bundle that covers
only that file), and copies the bundle to `oot_soh.apworld.sigstore.json` and to every bundle name the
manifest lists. The copies share the apworld's sha256, so one attestation covers all of them. The
GitHub release gets all of it as assets: the apworld, the `oot_soh-ap<version>.apworld` files, their
bundles and `oot_soh.apworld.json`. The Windows and Linux packages carry `oot_soh.apworld`,
`oot_soh.apworld.sigstore.json` and `oot_soh.apworld.json` under `archipelia/`.

### Local use

```
node tools/apworld/build-apworld.mjs          # writes build/archipelia-apworld/oot_soh.apworld
cmake ...                                     # configure (or re-run it) after the file exists
```

`soh/soh/Network/Archipelia/Archipelia.cmake` installs `archipelia/oot_soh.apworld`,
`archipelia/oot_soh.apworld.json` and `archipelia/oot_soh.apworld.sigstore.json` and copies them next to the built game, each only if it
exists in `ARCHIPELIA_APWORLD_DIR` (default `build/archipelia-apworld`) when CMake configures. A missing
file only prints a status line. A local build has no bundle, because only the release workflow can
sign; a client without a bundle joins a lobby as unlisted.

### What the lobby gets in `hello`

The client reads `archipelia/oot_soh.apworld`, takes its SHA-256 itself and puts it in
`worlds[].sha256` (with the size and the game), then reads `archipelia/oot_soh.apworld.sigstore.json`
and sends the parsed JSON as `worlds[].proof` = `{ "method": "github-attestation", "bundle": <bundle> }`.
The lobby checks the bundle against its Sigstore trusted root, the repo and workflow in the registry
entry, and that the in-toto subject digest equals the apworld's SHA-256. For that, the Archipelia
`registry/registry.json` needs a client entry for this repo with workflow
`.github/workflows/release.yml` and `refs` that match the tags the release is signed from
(`refs/tags/v...`; check whether the registry accepts a pattern or needs each tag).
