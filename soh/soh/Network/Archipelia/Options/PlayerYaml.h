#pragma once

#ifdef __cplusplus

#include <optional>
#include <string>
#include <vector>

#include "soh/Network/Archipelia/Options/OptionValues.h"

// The Archipelago player YAML of a slot: written exactly like the Archipelia client-kit's buildPlayerYaml
// (YamlEmit.h), and read back for import.

namespace Archipelia {

struct PlayerYamlResult {
    bool ok = false;
    std::string text;                 // the YAML, empty when !ok
    std::vector<std::string> issues; // every problem found, one line each, when !ok

    // The issues as one message, headed like the kit's.
    std::string ErrorText() const;
};

// name: <slot>, [description: <description>], game: <game>, <game>: { every option that has a value, in schema
// order }. The slot and game are checked like the kit (slot: 1..16 code points, no outer spaces, no control
// characters, no braces; game: not blank, not a top level key). Each value is checked against its row again;
// a choice that is the row's "random" is written as that choice's id, a numeric choice as a number. Not
// ported: preRolled, withDefaults (OptionValues already holds the defaults), allowRoll, allowUnknown.
PlayerYamlResult RenderPlayerYaml(const std::string& slot, const std::string& game, const OptionValues& values,
                                  const OptionSchema& schema,
                                  const std::optional<std::string>& description = std::nullopt);

struct ParsedPlayerYaml {
    explicit ParsedPlayerYaml(const OptionSchema& schema) : values(schema) {}

    bool ok = false;
    std::string error;                // why the import failed, when !ok
    std::string slot;                 // top level name
    std::string game;                 // top level game
    std::optional<std::string> description;
    OptionValues values;              // schema defaults plus what the file sets
    std::vector<std::string> warnings; // what was left out and why (unknown, unsupported or refused options)
};

// Reads a standard Archipelago player YAML for this game. Needs top level name and game, and a section named
// after the game. If options.meta.json gave the schema a game name, the file must be for it.
//
// Reads: block mappings and block sequences (a sequence may sit at its key's indent), flow [..] and {..} on one
// line, plain, 'single' and "double" quoted scalars on one line (all the YAML escapes), comments, one leading
// "---". Plain scalars follow YAML 1.1 as PyYAML reads them: null/~, true/false/yes/no/on/off in any usual case,
// decimal, 0x hex and 0-prefixed octal integers, floats with a dot.
// Weighted options (`option: {value: weight}` or the block form) are reduced to the value with the highest
// weight (the first one on a tie); name and game may be weighted the same way. The sections of other games and
// the keys requires, triggers are ignored with a warning. For a choice, a number that is not a choice value is
// taken as the choice's id, and an unquoted yes/no/on/off/true/false as the matching choice name. A set or list
// option takes a block or flow sequence of its names (quote a name YAML would read as a number or yes/no); a name
// that is not listed, or one given twice in a set, leaves the option out with a warning.
//
// Not supported (an error unless noted): several documents; anchors, aliases, tags and merge keys; block scalars
// (| and >); multi line scalars and flow collections; complex "? key" keys; tabs for indentation; underscores
// in numbers and .inf/.nan (read as text); weights that are not plain numbers, "random" and "random-*" values,
// lists on a non list option, and the common Archipelago options without a row (start_inventory, plando_items,
// item_links ...) are skipped with a warning; {player}/{number} in the name are kept as written.
ParsedPlayerYaml ParsePlayerYaml(const std::string& text, const OptionSchema& schema);

} // namespace Archipelia

#endif
