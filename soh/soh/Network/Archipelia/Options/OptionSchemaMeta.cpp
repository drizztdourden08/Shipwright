#include "soh/Network/Archipelia/Options/OptionSchema.h"

// The options.meta.json half of OptionSchema: game info, option groups and presets.

namespace Archipelia {

namespace {

using Problems = std::vector<std::string>;

// An optional text member; null (the exporter writes null for a missing version) counts as absent.
void ReadText(const Json& doc, const char* key, std::string& target, Problems& problems) {
    const Json* node = JsonField(doc, key);
    if (node == nullptr || node->is_null()) {
        return;
    }
    if (!node->is_string()) {
        problems.push_back(std::string("\"") + key + "\" must be a text.");
        return;
    }
    target = node->get<std::string>();
}

void ReadGroups(const Json* raw, const std::unordered_map<std::string, size_t>& rows, std::vector<OptionGroup>& groups,
                Problems& problems) {
    if (raw == nullptr) {
        return;
    }
    if (!raw->is_array()) {
        problems.push_back("\"groups\" must be a list.");
        return;
    }
    size_t index = 0;
    for (const Json& candidate : *raw) {
        const std::string label = "group " + std::to_string(index++);
        const Json* name = JsonField(candidate, "name");
        const Json* collapsed = JsonField(candidate, "startCollapsed");
        const Json* members = JsonField(candidate, "options");
        if (name == nullptr || !name->is_string() || name->get<std::string>().empty()) {
            problems.push_back(label + ": \"name\" must be a non-empty text.");
            continue;
        }
        OptionGroup group;
        group.name = name->get<std::string>();
        group.startCollapsed = collapsed != nullptr && collapsed->is_boolean() && collapsed->get<bool>();
        if (members == nullptr || !members->is_array()) {
            problems.push_back(group.name + ": \"options\" must be a list of option keys.");
            continue;
        }
        for (const Json& member : *members) {
            if (!member.is_string() || rows.count(member.get<std::string>()) == 0) {
                problems.push_back(group.name + ": " + DescribeValue(member) + " is not an option of the schema.");
            } else {
                group.options.push_back(member.get<std::string>());
            }
        }
        groups.push_back(std::move(group));
    }
}

void ReadPresets(const Json* raw, std::vector<Preset>& presets, Problems& problems) {
    if (raw == nullptr) {
        return;
    }
    if (!raw->is_object()) {
        problems.push_back("\"presets\" must be an object of presets.");
        return;
    }
    for (const auto& [name, values] : raw->items()) {
        if (!values.is_object()) {
            problems.push_back("preset " + name + ": must be an object of option values.");
            continue;
        }
        Preset preset;
        preset.name = name;
        for (const auto& [key, value] : values.items()) {
            preset.values.emplace_back(key, value);
        }
        presets.push_back(std::move(preset));
    }
}

} // namespace

bool OptionSchema::LoadMeta(const std::string& metaJson, std::string& error) {
    Json doc;
    if (!ParseJsonText(metaJson, "option meta", doc, error)) {
        return false;
    }
    if (!doc.is_object()) {
        error = "The option meta must be an object (the options.meta.json of the world).";
        return false;
    }
    OptionSchema next = *this;
    next.groups_.clear();
    next.presets_.clear();
    Problems problems;
    ReadText(doc, "game", next.game_, problems);
    ReadText(doc, "worldVersion", next.worldVersion_, problems);
    ReadText(doc, "minimumApVersion", next.minimumApVersion_, problems);
    ReadGroups(JsonField(doc, "groups"), index_, next.groups_, problems);
    ReadPresets(JsonField(doc, "presets"), next.presets_, problems);
    if (!problems.empty()) {
        error = "The option meta is not valid:";
        for (const std::string& problem : problems) {
            error += "\n- " + problem;
        }
        return false;
    }
    *this = std::move(next);
    return true;
}

} // namespace Archipelia
