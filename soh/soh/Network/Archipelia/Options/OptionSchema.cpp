#include "soh/Network/Archipelia/Options/OptionSchema.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_set>

#include "soh/Network/Archipelia/Options/OptionCheck.h"

namespace Archipelia {

namespace {

using Problems = std::vector<std::string>;

struct KindName {
    const char* name;
    OptionKind kind;
};

const KindName kKindNames[] = {
    { "toggle", OptionKind::Toggle }, { "choice", OptionKind::Choice }, { "range", OptionKind::Range },
    { "text", OptionKind::Text },     { "dict", OptionKind::Dict },     { "set", OptionKind::Set },
    { "list", OptionKind::List },
};

bool ParseChoices(const Json* raw, OptionDef& def) {
    if (raw == nullptr || !raw->is_array() || raw->empty()) {
        return false;
    }
    for (const Json& candidate : *raw) {
        const Json* value = JsonField(candidate, "value");
        const Json* id = JsonField(candidate, "id");
        int64_t idNumber = 0;
        if (value == nullptr || !value->is_string() || id == nullptr || !JsonIntegral(*id, idNumber)) {
            return false;
        }
        def.choices.push_back({ value->get<std::string>(), idNumber });
    }
    return true;
}

bool ParseRange(const Json* raw, OptionDef& def) {
    const Json* low = raw == nullptr ? nullptr : JsonField(*raw, "min");
    const Json* high = raw == nullptr ? nullptr : JsonField(*raw, "max");
    if (low == nullptr || high == nullptr || !JsonToDouble(*low, def.rangeMin) || !JsonToDouble(*high, def.rangeMax)) {
        return false;
    }
    return def.rangeMin <= def.rangeMax;
}

// A non-empty list of non-empty texts without a repeat.
bool ParseNames(const Json* raw, OptionDef& def, std::string& problem) {
    std::unordered_set<std::string> seen;
    if (raw == nullptr || !raw->is_array() || raw->empty()) {
        problem = "a set or list needs a non-empty \"names\" list of texts.";
        return false;
    }
    for (const Json& candidate : *raw) {
        if (!candidate.is_string() || candidate.get<std::string>().empty()) {
            problem = "a set or list needs a non-empty \"names\" list of texts.";
            return false;
        }
        if (!seen.insert(candidate.get<std::string>()).second) {
            problem = "\"names\" lists a name twice.";
            return false;
        }
        def.names.push_back(candidate.get<std::string>());
    }
    return true;
}

void ParseNameList(const Json& raw, const std::string& label, OptionDef& def, Problems& problems) {
    std::string problem;
    if (!ParseNames(JsonField(raw, "names"), def, problem)) {
        problems.push_back(label + ": " + problem);
        return;
    }
    Json stored;
    std::string error;
    if (def.hasDefault && !CheckOptionValue(def, def.defaultValue, stored, error)) {
        problems.push_back("default of " + error);
    }
}

void ParseDetails(const Json& raw, const std::string& label, OptionDef& def, Problems& problems) {
    const Json* displayName = JsonField(raw, "displayName");
    const Json* description = JsonField(raw, "description");
    const Json* locked = JsonField(raw, "locked");
    const Json* defaultValue = JsonField(raw, "default");
    if (displayName != nullptr && displayName->is_string()) {
        def.displayName = displayName->get<std::string>();
    }
    if (description != nullptr && description->is_string()) {
        def.description = description->get<std::string>();
    }
    if (locked != nullptr && locked->is_boolean()) {
        def.locked = locked->get<bool>();
    }
    if (defaultValue != nullptr) {
        def.hasDefault = true;
        def.defaultValue = *defaultValue;
    }
    if (def.kind == OptionKind::Choice) {
        if (!ParseChoices(JsonField(raw, "choices"), def)) {
            problems.push_back(label + ": a choice needs a non-empty \"choices\" list of { value, id }.");
        }
        const Json* numeric = JsonField(raw, "numeric");
        def.numeric = numeric != nullptr && numeric->is_boolean() && numeric->get<bool>();
    }
    if (def.kind == OptionKind::Range && !ParseRange(JsonField(raw, "range"), def)) {
        problems.push_back(label + ": a range needs \"range\" as { min, max } with min not above max.");
    }
    if (def.kind == OptionKind::Set || def.kind == OptionKind::List) {
        ParseNameList(raw, label, def, problems);
    }
}

// Returns true when the row is usable. Problems are appended for every defect found.
bool ParseRow(const Json& raw, size_t index, OptionDef& def, Problems& problems) {
    const std::string position = "row " + std::to_string(index);
    if (!raw.is_object()) {
        problems.push_back(position + ": must be an object.");
        return false;
    }
    const Json* key = JsonField(raw, "key");
    const Json* type = JsonField(raw, "type");
    const bool keyOk = key != nullptr && key->is_string() && !key->get<std::string>().empty();
    if (!keyOk) {
        problems.push_back(position + ": \"key\" must be a non-empty text.");
    }
    const std::string label = keyOk ? key->get<std::string>() : position;
    bool typeOk = false;
    if (type != nullptr && type->is_string()) {
        for (const KindName& entry : kKindNames) {
            if (type->get<std::string>() == entry.name) {
                def.kind = entry.kind;
                typeOk = true;
            }
        }
    }
    if (!typeOk) {
        problems.push_back(label + ": \"type\" must be one of toggle, choice, range, text, dict, set, list.");
    }
    if (!keyOk || !typeOk) {
        return false;
    }
    def.key = label;
    const size_t before = problems.size();
    ParseDetails(raw, label, def, problems);
    return problems.size() == before;
}

bool ReadTextFile(const std::string& path, std::string& text) {
    const std::u8string utf8Path(reinterpret_cast<const char8_t*>(path.data()), path.size());
    std::ifstream file(std::filesystem::path(utf8Path), std::ios::binary);
    if (!file) {
        return false;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    text = buffer.str();
    return true;
}

} // namespace

bool OptionSchema::LoadOptions(const std::string& optionsJson, std::string& error) {
    Json raw;
    if (!ParseJsonText(optionsJson, "option schema", raw, error)) {
        return false;
    }
    if (!raw.is_array()) {
        error = "The option schema must be a list of option rows (the options.json of the world).";
        return false;
    }
    OptionSchema next;
    Problems problems;
    size_t index = 0;
    for (const Json& candidate : raw) {
        OptionDef def;
        if (ParseRow(candidate, index++, def, problems)) {
            if (next.index_.count(def.key) != 0) {
                problems.push_back(def.key + ": listed twice.");
            } else {
                next.index_[def.key] = next.options_.size();
                next.options_.push_back(std::move(def));
            }
        }
    }
    if (!problems.empty()) {
        error = "The option schema is not valid:";
        for (const std::string& problem : problems) {
            error += "\n- " + problem;
        }
        return false;
    }
    *this = std::move(next);
    return true;
}

bool OptionSchema::LoadFiles(const std::string& optionsPath, const std::string& metaPath, std::string& error) {
    std::string text;
    if (!ReadTextFile(optionsPath, text)) {
        error = "Cannot read " + optionsPath + ".";
        return false;
    }
    OptionSchema next;
    if (!next.LoadOptions(text, error)) {
        return false;
    }
    if (!metaPath.empty() && ReadTextFile(metaPath, text) && !next.LoadMeta(text, error)) {
        return false;
    }
    *this = std::move(next);
    return true;
}

const std::vector<OptionDef>& OptionSchema::Options() const {
    return options_;
}

const OptionDef* OptionSchema::Find(const std::string& key) const {
    const auto it = index_.find(key);
    return it == index_.end() ? nullptr : &options_[it->second];
}

const std::vector<OptionGroup>& OptionSchema::Groups() const {
    return groups_;
}

const std::vector<Preset>& OptionSchema::Presets() const {
    return presets_;
}

const Preset* OptionSchema::FindPreset(const std::string& name) const {
    for (const Preset& preset : presets_) {
        if (preset.name == name) {
            return &preset;
        }
    }
    return nullptr;
}

const std::string& OptionSchema::Game() const {
    return game_;
}

const std::string& OptionSchema::WorldVersion() const {
    return worldVersion_;
}

const std::string& OptionSchema::MinimumApVersion() const {
    return minimumApVersion_;
}

} // namespace Archipelia
