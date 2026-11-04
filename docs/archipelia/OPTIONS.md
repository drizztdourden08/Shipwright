# Options: the Randomizer tab is the options page

Board item I-26. Owner's rule (2026-11-03): the game options are not drawn a second time. The player YAML takes them
from the Randomizer tab; the Archipelia Options page keeps only what the Randomizer tab has no setting for.

Status: written without a build or a run (coder agents do not build). `tests/yaml-golden/rando_check` and its goldens are
unverified until the checker runs them.

## Flow

```
Randomizer tab CVars --ReadFromRandomizer--> RandoReading (apworld values + ignored settings)
                                                   |  ApplyReading
OptionsState values (Archipelago-only rows) -------+--> MergedValues --> RenderPlayerYaml --> Join / Export / Copy
Import YAML / Paste YAML --ParsePlayerYaml--> values --WriteToRandomizer--> Randomizer tab CVars (saved like the menu)
```

- `Options/RandoSettingsMap.{h,cpp}`: pure map, no game state (compiled by `tests/yaml-golden`). `RandoSettingSource` is the
  Randomizer tab (CVars in the game, a fixture in the test). `ReadRandoSettings`, `PlanRandoWrites`, `IsRandoFedKey`,
  `ArchipelagoOnlyKeys`.
- `Options/RandoSettingsBridge.{h,cpp}`: the game side. `ReadFromRandomizer(schema)` (cheap, called every frame by the
  preview) and `WriteToRandomizer(values, schema)` (sets the CVars, enabled tricks, `UpdateAllOptions`, refreshes the
  Randomizer menus, saves).
- `Archipelago/ApNames.{h,cpp}`: the one-to-one rules (`OptionRules`) now have both directions, `ToSohIndex` (used by the seed
  builder on slot_data) and `ToApValue` (its inverse), so the two cannot drift. The rows set with code
  (`ApSeedBuilderOptions.cpp`: starting age, Zelda skip, trials, triforce hunt, Ganon's boss key and soul, fish, tricks)
  have their inverse in `RandoSettingsMap.cpp` next to the forward plan; change them together.
- `Gui/OptionsState`: holds only the Archipelago-only values (persisted as such in `OptionValues` CVar JSON). `Preview()`
  merges the live Randomizer reading over them. `ImportYamlText` replaces the values, then writes the file's game options to
  the Randomizer tab. Own presets and the meta presets are gone from the page (SoH's own Presets menu applies Randomizer
  presets).
- `Gui/OptionsPanel`: `DrawOptionsStep()`, the Options step (step 1) of the Archipelia page's wizard (no left menu; the
  player name is on the Join lobby / Connect step). Row 1: the note that every game option comes from the Randomizer tab,
  the Open Randomizer tab button, a one-line "N settings left out of the YAML" (tooltip lists them), the YAML path,
  Import / Export / Copy / Paste / Reset and a collapsed YAML preview. Row 2: a line saying the options go into the player
  YAML sent when joining, then two columns with the Archipelago-only rows by concern (World, Logic, Item pool & traps |
  Prices, Other; `Other` catches any schema key no group names). Locked while connected or in a lobby, as before.
  `DrawOptionsReadOnly()` draws the same groups greyed out at the bottom of the Playing step.

## Archipelago-only rows (15, editable on the page)

`kakariko_gate`, `enable_all_tricks`, `shuffle_shops_minimum_price`, `shuffle_shops_maximum_price`,
`shop_affordable_prices`, `shuffle_scrubs_minimum_price`, `shuffle_scrubs_maximum_price`, `scrub_affordable_prices`,
`shuffle_merchants_minimum_price`, `shuffle_merchants_maximum_price`, `merchant_affordable_prices`,
`complete_mask_quest`, `item_pool`, `ice_trap_count`, `ice_trap_filler_replacement`.

The Randomizer tab has item pool, ice trap and price settings too, but the apworld decides those on the server, so the YAML
rows stay their own and the SoH ones are listed as ignored when changed.

## Ignored Randomizer settings (named on the page when not at their default)

- Forced off by the builder, the apworld does not model them: grab, climb, crawl, open chest, speak shuffles, Zelda's
  letter and scarecrow song shuffles, rocks, boulders, bushes, signs, icicles, red ice, wonder items, silver rupees,
  butterfly fairies, beggar, chest minigame, masks, bean souls, every entrance shuffle, owl drops, warp songs, overworld
  spawns, Ganon's tower entrance, progressive Goron sword, shop shields and tunics refill, early Granny's shop.
- Not representable (`ApNames::NotRepresentableOptions`): item pool, ice trap settings, shop, scrub and merchant price
  rules, hint distribution, loach hint, warp song hints, skip child stealth, skip planting beans, swordless Epona items, bunny
  hood, masks as adult, Link's pocket reward, damage multiplier, all checks reachable, key rings in the chest game, starting
  skulltula tokens, and the starting items and masks the apworld takes as `start_inventory`.
- MQ dungeon settings, and any later `RSK_SHUFFLE_*` the apworld does not know.
- Values with no apworld choice: starting age Random, Ganon's trials Random Number, a win condition other than Defeat Ganon
  or Triforce pieces, key rings Random, fishsanity Hyrule Loach only, Ganon's boss key own dungeon / any dungeon /
  overworld / start with / triforce pieces, Ganon's soul triggers, dungeon rewards own dungeon, bridge triforce pieces.

## Lossy or one-way mappings

- Weird egg "skip Talon" reads as vanilla (the builder sets it itself with `skip_child_zelda`).
- `shuffle_boss_souls`: on and "on plus Ganon's" are one SoH setting; read as "on plus Ganon's" when Ganon's soul is not
  "start with". Written back as Ganon's soul Anywhere / Start with.
- `ganons_castle_boss_key = lacs_vanilla` is written to the tab as Anywhere (with a note on Import); the tab has no LACS
  vanilla.
- Triforce hunt: required count is read as a rounded percentage of the total, written back as the rounded count (a
  non-whole percentage does not round-trip); total is clamped 1..100, counts to the schema ranges.
- `enable_all_tricks` has no Tricks tab counterpart (the tab lists tricks one by one), so it stays an Archipelago-only row.
- Tricks are read in schema order (the YAML does not depend on click order); unknown names are dropped on write.

## Tests

`tests/yaml-golden/rando_check.cpp` with `tests/yaml-golden/rando/`: scenarios of Randomizer settings (by enum name) against
the shipped `data/options.json`. Each has an `.expected.txt` (the YAML lines that differ from the apworld defaults, then
`# ignored` and the names) written by reasoning from the rules, plus a round trip through `PlanRandoWrites`. Run with the
`rando-bridge` ctest after building `tests/yaml-golden`. The goldens are unverified until a run confirms them.

## Autotest

`options.preset` is a SoH preset name (e.g. `Rando Seed Settings - Beginner`), its Randomizer section only. `options.values`
keys the Randomizer tab feeds go through `WriteToRandomizer`, the Archipelago-only ones through `OptionsState::SetValue`.
`importYaml` is unchanged (Import YAML now also writes the tab). See `AUTOTEST.md`.
