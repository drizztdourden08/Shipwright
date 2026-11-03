#include "soh/Network/Archipelia/Options/PlayerYaml.h"

#include "soh/Network/Archipelia/Options/YamlParse.h"
#include "soh/Network/Archipelia/Options/YamlScalar.h"

// ParsePlayerYaml: maps a parsed player YAML onto an OptionValues. What is read and what is not is listed on the
// declaration in PlayerYaml.h.

namespace Archipelia {

namespace {

const char* const kCommonKeys[] = { "accessibility",    "progression_balancing", "local_items",
                                    "non_local_items",  "start_inventory",       "start_inventory_from_pool",
                                    "start_hints",      "start_location_hints",  "exclude_locations",
                                    "priority_locations", "item_links",          "plando_items",
                                    "plando_connections" };

bool IsCommonKey(const std::string& key) {
    for (const char* common : kCommonKeys) {
        if (key == common) {
            return true;
        }
    }
    return false;
}

bool EqualsIgnoreCase(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); i++) {
        const char x = a[i] >= 'A' && a[i] <= 'Z' ? static_cast<char>(a[i] + 32) : a[i];
        const char y = b[i] >= 'A' && b[i] <= 'Z' ? static_cast<char>(b[i] + 32) : b[i];
        if (x != y) {
            return false;
        }
    }
    return true;
}

// {value: weight, ...}: the value with the highest weight, the first one on a tie.
bool PickWeighted(const Json& node, std::string& picked, std::string& problem) {
    double best = 0;
    bool found = false;
    for (const auto& [value, weight] : node.items()) {
        double number = 0;
        if (!JsonToDouble(weight, number) || number < 0) {
            problem = "the weight of \"" + value + "\" is not a plain number";
            return false;
        }
        if (number > best) {
            best = number;
            picked = value;
            found = true;
        }
    }
    if (!found) {
        problem = "no value has a weight above 0";
    }
    return found;
}

// Name, game and description: text, or a weighted mapping of texts.
bool TextOf(const Json& node, std::string& out, std::string& problem) {
    if (node.is_string()) {
        out = node.get<std::string>();
    } else if (node.is_number()) {
        FormatJsonNumber(node, out);
    } else if (node.is_object()) {
        return PickWeighted(node, out, problem);
    } else {
        problem = "must be a text";
        return false;
    }
    return true;
}

// Set, with the two readings of a YAML value that the plain Set does not know: a number as a choice id, and an
// unquoted yes/no/on/off/true/false as the choice of that name.
bool SetImported(OptionValues& values, const OptionDef& def, const Json& value, std::string& error) {
    if (values.Set(def.key, value, &error)) {
        return true;
    }
    if (def.kind != OptionKind::Choice) {
        return false;
    }
    int64_t id = 0;
    if (value.is_number() && JsonIntegral(value, id)) {
        for (const OptionChoice& choice : def.choices) {
            if (choice.id == id) {
                return values.Set(def.key, choice.value);
            }
        }
    }
    if (value.is_boolean()) {
        const bool on = value.get<bool>();
        const char* const names[] = { on ? "true" : "false", on ? "yes" : "no", on ? "on" : "off" };
        for (const char* name : names) {
            for (const OptionChoice& choice : def.choices) {
                if (EqualsIgnoreCase(choice.value, name)) {
                    return values.Set(def.key, choice.value);
                }
            }
        }
    }
    return false;
}

void ImportOption(ParsedPlayerYaml& result, const OptionSchema& schema, const std::string& key, const Json& node) {
    const OptionDef* def = schema.Find(key);
    if (def == nullptr) {
        result.warnings.push_back(key + (IsCommonKey(key) ? ": a common Archipelago option this model does not hold, "
                                                           "left out."
                                                         : ": not an option of this schema, left out."));
        return;
    }
    const bool takesObject = def->kind == OptionKind::Dict;
    const bool takesArray = def->kind == OptionKind::Set || def->kind == OptionKind::List;
    Json value = node;
    if (node.is_object() && !takesObject) {
        std::string picked;
        std::string problem;
        if (!PickWeighted(node, picked, problem)) {
            result.warnings.push_back(key + ": weighted option left out, " + problem + ".");
            return;
        }
        value = def->kind == OptionKind::Text ? Json(picked) : ResolveYamlScalar(picked);
    } else if (node.is_array() && !takesObject && !takesArray) {
        result.warnings.push_back(key + ": a list is not a value of this option, left out.");
        return;
    } else if (def->kind == OptionKind::Text && node.is_number()) {
        std::string text;
        FormatJsonNumber(node, text);
        value = text;
    }
    std::string error;
    if (!SetImported(result.values, *def, value, error)) {
        result.warnings.push_back(error + " Left out.");
    }
}

bool Reject(ParsedPlayerYaml& result, const std::string& message) {
    result.error = message;
    return false;
}

bool ReadHeader(const Json& doc, const OptionSchema& schema, ParsedPlayerYaml& result) {
    const Json* name = JsonField(doc, "name");
    const Json* game = JsonField(doc, "game");
    const Json* description = JsonField(doc, "description");
    std::string problem;
    if (name == nullptr || game == nullptr) {
        return Reject(result, "The player YAML needs a top level \"name\" and \"game\".");
    }
    if (!TextOf(*name, result.slot, problem)) {
        return Reject(result, "name: " + problem + ".");
    }
    if (!TextOf(*game, result.game, problem)) {
        return Reject(result, "game: " + problem + ".");
    }
    if (description != nullptr && !description->is_null()) {
        std::string text;
        if (!TextOf(*description, text, problem)) {
            return Reject(result, "description: " + problem + ".");
        }
        result.description = text;
    }
    if (!schema.Game().empty() && result.game != schema.Game()) {
        return Reject(result, "This player YAML is for the game \"" + result.game + "\", not \"" + schema.Game() + "\".");
    }
    return true;
}

} // namespace

ParsedPlayerYaml ParsePlayerYaml(const std::string& text, const OptionSchema& schema) {
    ParsedPlayerYaml result(schema);
    Json doc;
    if (!ParseYaml(text, doc, result.error)) {
        return result;
    }
    if (!doc.is_object()) {
        Reject(result, "The player YAML must be a mapping with name and game at the top level.");
        return result;
    }
    if (!ReadHeader(doc, schema, result)) {
        return result;
    }
    const Json* section = JsonField(doc, result.game.c_str());
    if (section == nullptr) {
        Reject(result, "The player YAML has no section named \"" + result.game + "\".");
        return result;
    }
    if (!section->is_null() && !section->is_object()) {
        Reject(result, "The section \"" + result.game + "\" must be a mapping of options.");
        return result;
    }
    for (const auto& [key, node] : doc.items()) {
        if (key != "name" && key != "game" && key != "description" && key != result.game) {
            const bool other = node.is_object() && key != "requires" && key != "triggers";
            result.warnings.push_back(key + (other ? ": the section of another game, left out." : ": left out."));
        }
    }
    if (section->is_object()) {
        for (const auto& [key, node] : section->items()) {
            ImportOption(result, schema, key, node);
        }
    }
    result.ok = true;
    return result;
}

} // namespace Archipelia
