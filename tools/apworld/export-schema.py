#!/usr/bin/env python3
"""Export the options of the oot_soh apworld as an Archipelia client-kit `options.json`.

The script imports the real world module with an Archipelago checkout on sys.path, walks the
world's `options_dataclass` and `option_groups`, and writes:

  options.json        the flat list of option rows, exactly the format parsed by the client-kit's
                      `parseOptionSchema` (key, type, displayName, description, default,
                      choices, numeric, range, names). Nothing else is added to the rows.
  options.meta.json   what the client-kit format has no place for: the option groups (in the
                      world's display order) and the world's presets, with every value encoded
                      the way options.json encodes it.

Usage:
  python export-schema.py --ap-root <Archipelago root> --apworld <worlds/oot_soh folder> --out <dir>

Only the standard library is used. Anything the client-kit cannot express is listed in the
`skipped` list printed to stderr (a single JSON document), with the reason.
"""
from __future__ import annotations

import argparse
import importlib.util
import inspect
import json
import sys
from pathlib import Path
from typing import Any

# The names Archipelago adds to every world; the client-kit passes them without a schema row
# (AP_COMMON_OPTION_KEYS in client-kit schema.constants.ts).
KIT_COMMON_KEYS = frozenset({
    "accessibility", "progression_balancing", "local_items", "non_local_items", "start_inventory",
    "start_inventory_from_pool", "start_hints", "start_location_hints", "exclude_locations",
    "priority_locations", "item_links", "plando_items", "plando_connections",
})

SKIPPED: list[dict[str, str]] = []
NOTES: list[dict[str, str]] = []


def skip(key: str, kind: str, reason: str) -> None:
    SKIPPED.append({"key": key, "apType": kind, "reason": reason})


def note(key: str, message: str) -> None:
    NOTES.append({"key": key, "note": message})


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--ap-root", required=True, type=Path,
                        help="Archipelago root (the folder that holds Options.py and worlds/).")
    parser.add_argument("--apworld", required=True, type=Path,
                        help="Source folder of the world (the folder that holds __init__.py and archipelago.json).")
    parser.add_argument("--out", required=True, type=Path, help="Folder to write options.json and options.meta.json into.")
    parser.add_argument("--game", default=None, help="Game name, when the folder registers more than one world.")
    parser.add_argument("--lock", type=Path, default=None,
                        help="apworld.lock.json to check the world version against (a mismatch is only a warning).")
    return parser.parse_args()


def load_world(ap_root: Path, apworld: Path, game: str | None) -> tuple[Any, dict[str, Any]]:
    """Import the world as `worlds.<folder name>` and return (world class, archipelago.json)."""
    sys.path.insert(0, str(ap_root.resolve()))
    import worlds  # noqa: E402  (Archipelago's own package; loads the worlds bundled in ap_root)
    from worlds.AutoWorld import AutoWorldRegister  # noqa: E402

    folder = apworld.resolve()
    init = folder / "__init__.py"
    if not init.is_file():
        raise SystemExit(f"{init} not found: --apworld must be the world's source folder.")
    module_name = f"worlds.{folder.name}"
    spec = importlib.util.spec_from_file_location(module_name, init, submodule_search_locations=[str(folder)])
    if spec is None or spec.loader is None:
        raise SystemExit(f"Cannot import {init}.")
    module = importlib.util.module_from_spec(spec)
    sys.modules[module_name] = module
    setattr(worlds, folder.name, module)
    spec.loader.exec_module(module)

    candidates = [cls for name, cls in AutoWorldRegister.world_types.items()
                  if cls.__module__ == module_name or cls.__module__.startswith(module_name + ".")]
    if game is not None:
        candidates = [cls for cls in candidates if cls.game == game]
    if len(candidates) != 1:
        raise SystemExit(f"Expected one world registered by {folder.name}, found {[c.game for c in candidates]}; use --game.")
    manifest = json.loads((folder / "archipelago.json").read_text(encoding="utf-8"))
    return candidates[0], manifest


def doc_of(option_cls: type) -> str:
    # `__doc__` is not inherited by subclasses, so this is the option's own text.
    return inspect.cleandoc(option_cls.__doc__) if option_cls.__doc__ else ""


def choice_name(option_cls: Any, value: Any) -> Any:
    """The canonical name of a choice value (an id, an alias or a name); anything else is kept."""
    if isinstance(value, bool):
        value = int(value)
    if isinstance(value, int) and value in option_cls.name_lookup:
        return option_cls.name_lookup[value]
    if isinstance(value, str) and value in option_cls.options:
        return option_cls.name_lookup[option_cls.options[value]]
    return value


def kind_of(option_cls: type, opts: Any) -> str | None:
    """Map an Archipelago option class to a client-kit row type, or None when it has none."""
    if issubclass(option_cls, opts.Toggle):
        return "toggle"
    if issubclass(option_cls, opts.Range):  # includes NamedRange
        return "range"
    if issubclass(option_cls, opts.Choice):  # includes TextChoice and the plando-boss options
        return "choice"
    if issubclass(option_cls, opts.FreeText):
        return "text"
    if issubclass(option_cls, opts.OptionDict):  # includes OptionCounter and ItemDict
        return "dict"
    if issubclass(option_cls, opts.OptionSet):  # includes ItemSet and LocationSet
        return "set"
    if issubclass(option_cls, opts.OptionList):
        return "list"
    return None


def names_of(option_cls: Any, world: Any) -> list[str]:
    """The names a set or list may hold: its valid_keys, or the world's item/location names for ItemSet/LocationSet."""
    keys = set(getattr(option_cls, "valid_keys", None) or ())
    if not keys and getattr(option_cls, "verify_item_name", False):
        keys = set(world.item_names)
    if not keys and getattr(option_cls, "verify_location_name", False):
        keys = set(world.location_names)
    return sorted(keys)


def skip_reason(option_cls: type, opts: Any) -> str:
    return "no client-kit row kind (toggle, choice, range, text, dict, set, list) can hold this option type"


def row_of(key: str, option_cls: type, kind: str, opts: Any, world: Any) -> dict[str, Any] | None:
    row: dict[str, Any] = {"key": key, "type": kind}
    display = getattr(option_cls, "display_name", None)
    row["displayName"] = display if isinstance(display, str) and display else key
    description = doc_of(option_cls)
    default = option_cls.default

    if kind == "toggle":
        row["default"] = bool(default)
    elif kind == "choice":
        choices = [{"value": name, "id": option_id} for option_id, name in sorted(option_cls.name_lookup.items())]
        row["default"] = choice_name(option_cls, default)
        row["choices"] = choices
        row["numeric"] = False
        if option_cls.aliases:
            note(key, f"aliases not listed as choices: {', '.join(sorted(option_cls.aliases))}")
        if issubclass(option_cls, opts.TextChoice):
            note(key, "TextChoice also takes free text in Archipelago; only the listed choices are expressible")
    elif kind == "range":
        low, high = option_cls.range_start, option_cls.range_end
        special = dict(getattr(option_cls, "special_range_names", {}) or {})
        if special:
            # A named special value may lie outside the plain range; widen so the kit accepts it.
            low = min([low, *special.values()])
            high = max([high, *special.values()])
            listing = ", ".join(f"{name}={value}" for name, value in sorted(special.items(), key=lambda item: item[1]))
            description = (description + "\n\n" if description else "") + f"Special values: {listing}."
            note(key, f"NamedRange: range widened to {low}..{high} to include special values ({listing}); "
                      "the names themselves are not expressible")
        row["default"] = default
        row["range"] = {"min": low, "max": high}
    elif kind == "text":
        row["default"] = default if isinstance(default, str) else ""
    elif kind == "dict":
        row["default"] = dict(default) if default else {}
        if getattr(option_cls, "valid_keys", None):
            note(key, "valid_keys of the dict are not expressible")
    elif kind in ("set", "list"):
        names = names_of(option_cls, world)
        listed = sorted(default) if kind == "set" else list(default)
        if not names:
            skip(key, option_cls.__name__, "a set or list without valid_keys: the client-kit needs a non-empty names list")
            return None
        if any(name not in names for name in listed):
            skip(key, option_cls.__name__, "the default holds a name that is not in valid_keys")
            return None
        row["default"] = listed
        row["names"] = names

    if description:
        row["description"] = description
    # Same field order as the other worlds' exporters: key, type, displayName, description, default, ...
    order = ["key", "type", "displayName", "description", "default", "choices", "numeric", "range", "names"]
    return {name: row[name] for name in order if name in row}


def encode_preset_value(option_cls: type | None, value: Any) -> Any:
    """Encode a preset value the way options.json encodes values (names for choices, bools for toggles)."""
    if isinstance(value, (set, frozenset, tuple)):
        return sorted(value) if isinstance(value, (set, frozenset)) else list(value)
    if option_cls is None:
        return value
    from Options import Choice, Toggle  # noqa: E402
    if issubclass(option_cls, Toggle) and isinstance(value, (bool, int)):
        return bool(value)
    if issubclass(option_cls, Choice):
        return choice_name(option_cls, value)
    return value


def main() -> int:
    args = parse_args()
    world, manifest = load_world(args.ap_root, args.apworld, args.game)
    import Options as opts  # noqa: E402

    hints: dict[str, type] = dict(world.options_dataclass.type_hints)
    common_keys = KIT_COMMON_KEYS | set(opts.PerGameCommonOptions.type_hints)

    # Display order: the world's groups first (in order), then whatever is ungrouped (dataclass order).
    key_of = {cls: key for key, cls in hints.items()}
    ordered: list[str] = []
    groups_out: list[dict[str, Any]] = []
    for group in world.web.option_groups:
        keys = [key_of[cls] for cls in group.options if cls in key_of]
        keys = [key for key in keys if key not in ordered]
        ordered.extend(keys)
        groups_out.append({"name": group.name, "startCollapsed": bool(group.start_collapsed), "options": keys})
    ordered.extend(key for key in hints if key not in ordered)

    rows: list[dict[str, Any]] = []
    for key in ordered:
        option_cls = hints[key]
        if key in common_keys:
            note(key, "common Archipelago option: the client-kit passes it without a schema row")
            continue
        if option_cls.visibility == opts.Visibility.none:
            skip(key, option_cls.__name__, "hidden option (Visibility.none)")
            continue
        kind = kind_of(option_cls, opts)
        if kind is None:
            skip(key, option_cls.__name__, skip_reason(option_cls, opts))
            continue
        row = row_of(key, option_cls, kind, opts, world)
        if row is not None:
            rows.append(row)

    exported = {row["key"] for row in rows}
    for group in groups_out:
        group["options"] = [key for key in group["options"] if key in exported]
    groups_out = [group for group in groups_out if group["options"]]

    presets_out: dict[str, dict[str, Any]] = {}
    for name, preset in world.web.options_presets.items():
        encoded: dict[str, Any] = {}
        for key, value in preset.items():
            if key not in hints:
                skip(f"{name}/{key}", "preset", "preset key is not an option of the world")
                continue
            if key not in exported and key not in common_keys:
                skip(f"{name}/{key}", "preset", f"preset value of the skipped option {key}")
                continue
            encoded[key] = encode_preset_value(hints[key], value)
        presets_out[name] = encoded

    meta = {
        "game": world.game,
        "worldVersion": manifest.get("world_version"),
        "minimumApVersion": manifest.get("minimum_ap_version"),
        "groups": groups_out,
        "presets": presets_out,
    }

    args.out.mkdir(parents=True, exist_ok=True)
    (args.out / "options.json").write_text(json.dumps(rows, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    (args.out / "options.meta.json").write_text(json.dumps(meta, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    if args.lock is not None:
        lock = json.loads(args.lock.read_text(encoding="utf-8"))
        if lock.get("worldVersion") != manifest.get("world_version"):
            print(f"warning: {args.lock} pins world version {lock.get('worldVersion')}, "
                  f"the apworld says {manifest.get('world_version')}", file=sys.stderr)

    print(json.dumps({"exported": len(rows), "skipped": SKIPPED, "notes": NOTES}, indent=2, ensure_ascii=False), file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
