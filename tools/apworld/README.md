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
