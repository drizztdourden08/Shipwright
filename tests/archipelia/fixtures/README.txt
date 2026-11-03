Archipelia snapshot fixtures
============================

Hand-built ApSnapshot files for the debug console command "ap_build_fixture <file>" (ApSeedBuilderFixture.cpp). They
let the seed builder, the foreign items and the hints run without an Archipelago server. The result is the pending
seed: create a new file to play it.

Names and ids come from the oot_soh apworld (Enums.py, Locations.py, Items.py); shop purchases have no id, so 0.

Shape (the field names of ApSnapshot in ApInterfaces.h):

  uri, slotName, alias, roomSeed, team, slot
  slotData          fill_slot_data of the apworld, option name -> value
  players[]         { slot, alias, name, game }
  scouts            location name -> { locationId, itemId, itemName, itemGame, player, playerName, flags }
                    flags: 1 progression, 2 useful, 4 trap
  checkedLocations, missingLocations   lists of location names
  itemGroups, locationGroups           game -> group name -> member names
  staticHints       hint name -> [ { player, playerName, game, locationId, locationName } ]

Files
  snapshot-standard.json   slot 1 "Link", 2 players, apworld defaults, clear hints
  snapshot-shuffled.json   slot 2 "Zelda", 3 players, adult start, triforce hunt, required trials, shops with prices,
                           scrubs/cows/pots/fish/tokens shuffled, key rings, boss souls, ambiguous hints with groups

Regenerate by editing the JSON by hand; there is no generator in the repo.
