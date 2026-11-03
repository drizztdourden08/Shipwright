#pragma once

#ifdef __cplusplus

#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "soh/Network/Archipelia/Options/JsCompat.h"

// The option model of a world: the rows of its options.json (the Archipelia client-kit row format, written by
// tools/apworld/export-schema.py) and, optionally, the groups and presets of its options.meta.json.

namespace Archipelia {

// Set and List hold a list of names out of OptionDef::names. A Set refuses a name given twice, a List does not.
enum class OptionKind { Toggle, Choice, Range, Text, Dict, Set, List };

struct OptionChoice {
    std::string value;
    int64_t id = 0;
};

struct OptionDef {
    std::string key;
    OptionKind kind = OptionKind::Toggle;
    std::string displayName;
    std::string description;
    bool hasDefault = false;
    Json defaultValue;
    // Choice rows
    std::vector<OptionChoice> choices;
    bool numeric = false; // the choice values are numbers and are written as numbers
    // Range rows
    double rangeMin = 0;
    double rangeMax = 0;
    // Set and List rows: the names the value may hold, in the order of the file
    std::vector<std::string> names;
    // The row asks the UI not to let the player change it. The model itself does not refuse a Set.
    bool locked = false;
};

struct OptionGroup {
    std::string name;
    bool startCollapsed = false;
    std::vector<std::string> options;
};

// Values are encoded like options.json: toggles as booleans, choices as their names. A preset may name common
// Archipelago options that have no row; those are skipped when it is applied.
struct Preset {
    std::string name;
    std::vector<std::pair<std::string, Json>> values;
};

class OptionSchema {
  public:
    // Each loader replaces the schema only when it succeeds; on failure 'error' holds a readable, multi line
    // message and the schema is left as it was. Nothing throws.

    // options.json text: a list of rows. Clears any groups and presets loaded before.
    bool LoadOptions(const std::string& optionsJson, std::string& error);
    // options.meta.json text. Needs the rows loaded first (group members must be rows).
    bool LoadMeta(const std::string& metaJson, std::string& error);
    // Both files. A missing or empty metaPath means no groups and no presets; a meta file that exists but is
    // malformed is an error.
    bool LoadFiles(const std::string& optionsPath, const std::string& metaPath, std::string& error);

    const std::vector<OptionDef>& Options() const;
    const OptionDef* Find(const std::string& key) const;
    const std::vector<OptionGroup>& Groups() const;
    const std::vector<Preset>& Presets() const;
    const Preset* FindPreset(const std::string& name) const;
    const std::string& Game() const;
    const std::string& WorldVersion() const;
    const std::string& MinimumApVersion() const;

  private:
    std::vector<OptionDef> options_;
    std::unordered_map<std::string, size_t> index_;
    std::vector<OptionGroup> groups_;
    std::vector<Preset> presets_;
    std::string game_;
    std::string worldVersion_;
    std::string minimumApVersion_;
};

} // namespace Archipelia

#endif
