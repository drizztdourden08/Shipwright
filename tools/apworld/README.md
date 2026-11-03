# tools/apworld

`export-schema.py` turns the options of the `oot_soh` apworld into the `options.json` that the
Archipelia client-kit reads (`parseOptionSchema`), so SoH can draw its options screen from it and
build the player YAML.

## Pinned apworld

`apworld.lock.json` pins what the script was written against: repo `HarbourMasters/Archipelago-SoH`,
branch `oot-soh`, folder `worlds/oot_soh`, commit `7bd37c77ed3eb1939a694df4d8c191a17fef84ff`, world
version 1.4.2, minimum Archipelago 0.6.7. The script does not fetch anything; check that commit out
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
node tools/apworld/build-apworld.mjs [--out build/archipelia-apworld] [--lock tools/apworld/apworld.lock.json] [--source <worlds/oot_soh folder>]
```

It fetches only `worlds/oot_soh` at the commit in `apworld.lock.json` (shallow, sparse, partial git
fetch; it checks that `HEAD` is the pinned commit), adds `archipelago.json`, and writes
`<out>/oot_soh.apworld`. One JSON line on stdout gives `file`, `sha256`, `size`, `commit` and the
manifest. `--source` packs a folder you already have (it must be at the pinned commit when it is a git
checkout). The default `--out` is `build/archipelia-apworld`, which git ignores and CMake reads.

The script has the same shape as the Archipelia client-kit's `buildApworld` (one `oot_soh/` folder, the
manifest inside it, sorted entries, 1980-01-01 timestamps, mode 0644, no folder entries, LF line
endings in text files), but it has no dependency, so the `archipelia-kit` CLI (a GitHub Packages
install that needs a token) is not needed. One difference: entries are stored, not deflated, because
Node's zlib output can change between Node builds, while the kit gets a stable deflate from fflate. The
same commit gives the same bytes and the same sha256 anywhere. The script writes no `archipelia.json`
release manifest: that file is for listing a world repository, and this repo ships a client.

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

### Release and attestation

The `build-apworld` job of `.github/workflows/archipelia-release.yml` runs the script, attests
`oot_soh.apworld` with `actions/attest-build-provenance@v3` (a bundle that covers only that file), and
copies the bundle to `oot_soh.apworld.sigstore.json`. Both files go into the Windows and Linux
packages under `archipelia/` and into the GitHub release as assets.

### Local use

```
node tools/apworld/build-apworld.mjs          # writes build/archipelia-apworld/oot_soh.apworld
cmake ...                                     # configure (or re-run it) after the file exists
```

`soh/soh/Network/Archipelia/Archipelia.cmake` installs `archipelia/oot_soh.apworld` and
`archipelia/oot_soh.apworld.sigstore.json` and copies them next to the built game, each only if it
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
`.github/workflows/archipelia-release.yml` and `refs` that match the tags the release is signed from
(`refs/tags/archipelia-v...`; check whether the registry accepts a pattern or needs each tag).
