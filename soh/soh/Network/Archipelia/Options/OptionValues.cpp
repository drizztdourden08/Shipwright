#include "soh/Network/Archipelia/Options/OptionValues.h"

#include "soh/Network/Archipelia/Options/OptionCheck.h"

namespace Archipelia {

OptionValues::OptionValues(const OptionSchema& schema) : schema_(&schema) {
    ResetAll();
}

bool OptionValues::Set(const std::string& key, const Json& value, std::string* error) {
    const OptionDef* def = schema_->Find(key);
    std::string message;
    if (def == nullptr) {
        message = key + ": this world has no such option.";
    } else {
        Json stored;
        if (CheckOptionValue(*def, value, stored, message)) {
            values_[key] = std::move(stored);
            return true;
        }
    }
    if (error != nullptr) {
        *error = message;
    }
    return false;
}

const Json* OptionValues::Get(const std::string& key) const {
    const auto it = values_.find(key);
    return it == values_.end() ? nullptr : &it->second;
}

void OptionValues::Reset(const std::string& key) {
    values_.erase(key);
    const OptionDef* def = schema_->Find(key);
    if (def == nullptr || !def->hasDefault) {
        return;
    }
    Json stored;
    std::string error;
    if (CheckOptionValue(*def, def->defaultValue, stored, error)) {
        values_[key] = std::move(stored);
    }
}

void OptionValues::ResetAll() {
    values_.clear();
    defaultIssues_.clear();
    for (const OptionDef& def : schema_->Options()) {
        if (!def.hasDefault) {
            continue;
        }
        Json stored;
        std::string error;
        if (CheckOptionValue(def, def.defaultValue, stored, error)) {
            values_[def.key] = std::move(stored);
        } else {
            defaultIssues_.push_back("default of " + error);
        }
    }
}

size_t OptionValues::ApplyPreset(const Preset& preset, std::vector<std::string>* skipped) {
    size_t applied = 0;
    for (const auto& [key, value] : preset.values) {
        std::string error;
        if (schema_->Find(key) == nullptr) {
            error = key + ": not an option row of this schema (a common Archipelago option?).";
        } else if (Set(key, value, &error)) {
            applied++;
            continue;
        }
        if (skipped != nullptr) {
            skipped->push_back("preset " + preset.name + ", " + error);
        }
    }
    return applied;
}

const std::vector<std::string>& OptionValues::DefaultIssues() const {
    return defaultIssues_;
}

Json OptionValues::ToJson() const {
    Json json = Json::object();
    for (const OptionDef& def : schema_->Options()) {
        if (const Json* value = Get(def.key)) {
            json[def.key] = *value;
        }
    }
    return json;
}

bool OptionValues::FromJson(const Json& json, std::vector<std::string>* problems) {
    if (!json.is_object()) {
        return false;
    }
    ResetAll();
    for (const auto& [key, value] : json.items()) {
        std::string error;
        if (!Set(key, value, &error) && problems != nullptr) {
            problems->push_back(error);
        }
    }
    return true;
}

} // namespace Archipelia
