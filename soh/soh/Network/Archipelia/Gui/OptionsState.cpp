#include "OptionsState.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>
#include <spdlog/spdlog.h>

#include "soh/Network/Archipelia/Options/OptionsCVars.h"

namespace Archipelia {

// How long the values must stay unchanged before they are written to the config (a slider drag changes them on
// every frame).
static constexpr std::chrono::milliseconds kSaveDelay(800);

OptionsState& OptionsState::Instance() {
    static OptionsState instance;
    return instance;
}

static bool FileExists(const std::string& path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec);
}

// The schema file next to the executable, else the one in the user data folder. Empty when neither exists.
static std::string FindSchemaFile(const char* relative, std::vector<std::string>& searched) {
    const std::string candidates[] = { Ship::Context::GetPathRelativeToAppBundle(relative),
                                       Ship::Context::GetPathRelativeToAppDirectory(relative) };
    for (const std::string& candidate : candidates) {
        searched.push_back(candidate);
        if (FileExists(candidate)) {
            return candidate;
        }
    }
    return "";
}

void OptionsState::EnsureLoaded() {
    if (attempted_) {
        return;
    }
    attempted_ = true;
    LoadSchema();
}

void OptionsState::Reload() {
    Save();
    attempted_ = false;
    values_.reset();
    schema_.reset();
    loadError_.clear();
    previewValid_ = false;
    presetValid_ = false;
    EnsureLoaded();
}

void OptionsState::LoadSchema() {
    std::vector<std::string> searched;
    const std::string optionsPath = FindSchemaFile(ARCHIPELIA_SCHEMA_OPTIONS_FILE, searched);
    if (optionsPath.empty()) {
        std::string message = "The option schema (" ARCHIPELIA_SCHEMA_OPTIONS_FILE ") was not found. Looked in:";
        for (const std::string& path : searched) {
            message += "\n  " + path;
        }
        message += "\nThe build installs it next to the executable; copy options.json and options.meta.json there.";
        loadError_ = message;
        return;
    }
    std::vector<std::string> metaSearched;
    const std::string metaPath = FindSchemaFile(ARCHIPELIA_SCHEMA_META_FILE, metaSearched);

    auto schema = std::make_unique<OptionSchema>();
    std::string error;
    if (!schema->LoadFiles(optionsPath, metaPath, error)) {
        loadError_ = "Could not read the option schema " + optionsPath + ":\n" + error;
        return;
    }
    schema_ = std::move(schema);
    values_ = std::make_unique<OptionValues>(*schema_);
    LoadSavedValues();
}

void OptionsState::LoadSavedValues() {
    const char* saved = CVarGetString(CVAR_ARCHIPELIA_OPTION_VALUES, "");
    if (saved == nullptr || saved[0] == '\0') {
        return;
    }
    Json json;
    std::string error;
    if (!ParseJsonText(saved, "saved Archipelia options", json, error)) {
        SPDLOG_WARN("Archipelia: ignoring the saved options: {}", error);
        return;
    }
    std::vector<std::string> problems;
    if (!values_->FromJson(json, &problems)) {
        SPDLOG_WARN("Archipelia: the saved options are not an object, using the defaults");
        return;
    }
    for (const std::string& problem : problems) {
        SPDLOG_WARN("Archipelia: saved option skipped: {}", problem);
    }
}

void OptionsState::Save() {
    if (!dirty_ || !values_) {
        return;
    }
    dirty_ = false;
    CVarSetString(CVAR_ARCHIPELIA_OPTION_VALUES, values_->ToJson().dump().c_str());
    Ship::Context::GetRawInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
}

void OptionsState::Tick() {
    if (dirty_ && std::chrono::steady_clock::now() - lastChange_ >= kSaveDelay) {
        Save();
    }
}

void OptionsState::MarkChanged() {
    revision_++;
    dirty_ = true;
    lastChange_ = std::chrono::steady_clock::now();
}

bool OptionsState::Ready() const {
    return values_ != nullptr;
}

const std::string& OptionsState::LoadError() const {
    return loadError_;
}

const OptionSchema& OptionsState::Schema() const {
    static const OptionSchema empty;
    return schema_ ? *schema_ : empty;
}

const OptionValues& OptionsState::Values() const {
    return *values_;
}

uint32_t OptionsState::Revision() const {
    return revision_;
}

bool OptionsState::SetValue(const std::string& key, const Json& value, std::string& error) {
    if (!values_) {
        error = "The option schema is not loaded.";
        return false;
    }
    if (!values_->Set(key, value, &error)) {
        return false;
    }
    MarkChanged();
    return true;
}

void OptionsState::ResetOption(const std::string& key) {
    if (values_) {
        values_->Reset(key);
        MarkChanged();
    }
}

void OptionsState::ResetAll() {
    if (values_) {
        values_->ResetAll();
        MarkChanged();
    }
}

bool OptionsState::ApplyPreset(const std::string& presetName, std::string& message) {
    const Preset* preset = values_ ? schema_->FindPreset(presetName) : nullptr;
    if (preset == nullptr) {
        message = "There is no preset named \"" + presetName + "\".";
        return false;
    }
    values_->ResetAll();
    std::vector<std::string> skipped;
    const size_t applied = values_->ApplyPreset(*preset, &skipped);
    MarkChanged();
    message = "Loaded preset \"" + presetName + "\" (" + std::to_string(applied) + " options set).";
    for (const std::string& line : skipped) {
        message += "\n  skipped: " + line;
    }
    return true;
}

const std::string& OptionsState::PresetLabel() {
    if (!values_) {
        presetLabel_.clear();
        presetValid_ = false;
        return presetLabel_;
    }
    if (presetValid_ && presetRevision_ == revision_) {
        return presetLabel_;
    }
    presetValid_ = true;
    presetRevision_ = revision_;
    presetLabel_ = "Custom";
    const Json now = values_->ToJson();
    for (const Preset& preset : schema_->Presets()) {
        OptionValues candidate(*schema_);
        candidate.ApplyPreset(preset);
        if (candidate.ToJson() == now) {
            presetLabel_ = preset.name;
            return presetLabel_;
        }
    }
    if (OptionValues(*schema_).ToJson() == now) {
        presetLabel_ = "Default";
    }
    return presetLabel_;
}

std::string OptionsState::SlotName() const {
    const char* slot = CVarGetString(CVAR_ARCHIPELIA_SLOT_NAME, CVAR_ARCHIPELIA_SLOT_NAME_DEFAULT);
    return slot == nullptr ? "" : slot;
}

void OptionsState::SetSlotName(const std::string& slot) {
    CVarSetString(CVAR_ARCHIPELIA_SLOT_NAME, slot.c_str());
    Ship::Context::GetRawInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
}

const PlayerYamlResult& OptionsState::Preview() {
    const std::string slot = SlotName();
    if (!previewValid_ || previewRevision_ != revision_ || previewSlot_ != slot) {
        previewValid_ = true;
        previewRevision_ = revision_;
        previewSlot_ = slot;
        if (values_) {
            preview_ = RenderPlayerYaml(slot, schema_->Game(), *values_, *schema_);
        } else {
            preview_ = PlayerYamlResult();
        }
    }
    return preview_;
}

bool OptionsState::ImportYamlText(const std::string& text, std::string& message) {
    if (!values_) {
        message = "The option schema is not loaded.";
        return false;
    }
    ParsedPlayerYaml parsed = ParsePlayerYaml(text, *schema_);
    if (!parsed.ok) {
        message = parsed.error;
        return false;
    }
    *values_ = parsed.values;
    MarkChanged();
    if (!parsed.slot.empty()) {
        SetSlotName(parsed.slot);
    }
    message = "Imported the YAML for slot \"" + parsed.slot + "\".";
    for (const std::string& warning : parsed.warnings) {
        message += "\n  left out: " + warning;
    }
    return true;
}

bool OptionsState::ImportYamlFile(const std::string& path, std::string& message) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        message = "Could not open " + path + " for reading.";
        return false;
    }
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    return ImportYamlText(text, message);
}

bool OptionsState::ExportYamlText(std::string& text, std::string& message) {
    if (!values_) {
        message = "The option schema is not loaded.";
        return false;
    }
    const PlayerYamlResult& result = Preview();
    if (!result.ok) {
        message = result.ErrorText();
        return false;
    }
    text = result.text;
    return true;
}

bool OptionsState::ExportYamlFile(const std::string& path, std::string& message) {
    std::string text;
    if (!ExportYamlText(text, message)) {
        return false;
    }
    std::error_code ec;
    const std::filesystem::path target(path);
    if (target.has_parent_path()) {
        std::filesystem::create_directories(target.parent_path(), ec);
    }
    std::ofstream file(target, std::ios::binary | std::ios::trunc);
    if (!file) {
        message = "Could not open " + path + " for writing.";
        return false;
    }
    file << text;
    file.flush();
    if (!file) {
        message = "Writing " + path + " failed.";
        return false;
    }
    message = "Exported to " + path + ".";
    return true;
}

} // namespace Archipelia
