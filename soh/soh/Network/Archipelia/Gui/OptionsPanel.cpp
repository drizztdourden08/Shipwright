#include "OptionsPanel.h"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include <imgui.h>
#include <ship/Context.h>

#include "soh/Network/Archipelia/Gui/OptionsState.h"
#include "soh/Network/Archipelia/Gui/OptionsWidgets.h"
#include "soh/Network/Archipelia/Options/OptionsCVars.h"
#include "soh/SohGui/SohGui.hpp"
#include "soh/SohGui/UIWidgets.hpp"

namespace Archipelia {

using namespace UIWidgets;

// The outcome of the last toolbar action, shown under the toolbar.
static std::string sStatus;
static bool sStatusIsError = false;

static void SetStatus(const std::string& message, bool isError) {
    sStatus = message;
    sStatusIsError = isError;
}

static bool ToolbarButton(const char* label) {
    return Button(label, ButtonOptions().Size(Sizes::Inline).Color(THEME_COLOR));
}

static void DrawSlotName() {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Slot name");
    ImGui::SameLine();
    CVarInputString("##ArchipeliaSlotName", CVAR_ARCHIPELIA_SLOT_NAME,
                    InputOptions()
                        .Color(THEME_COLOR)
                        .DefaultValue(CVAR_ARCHIPELIA_SLOT_NAME_DEFAULT)
                        .Size(ImVec2(ImGui::GetFontSize() * 14, 0))
                        .Tooltip("The name of your slot in the multiworld (1 to 16 characters).")
                        .LabelPosition(LabelPositions::None));
}

static void DrawPresetRow(OptionsState& state) {
    static int32_t presetIndex = 0;
    const std::vector<Preset>& presets = state.Schema().Presets();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Preset:");
    ImGui::SameLine();
    if (presets.empty()) {
        ImGui::TextDisabled("(none)");
    } else {
        std::vector<std::string> names;
        for (const Preset& preset : presets) {
            names.push_back(preset.name);
        }
        presetIndex = std::clamp<int32_t>(presetIndex, 0, static_cast<int32_t>(names.size()) - 1);
        Combobox<int32_t>("##ArchipeliaPreset", &presetIndex, names,
                          ComboboxOptions().Color(THEME_COLOR).LabelPosition(LabelPositions::None));
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(presets.empty());
    if (ToolbarButton("Load preset") && !presets.empty()) {
        std::string message;
        const bool ok = state.ApplyPreset(presets[presetIndex].name, message);
        SetStatus(message, !ok);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ToolbarButton("Reset")) {
        state.ResetAll();
        SetStatus("All options are back to their defaults.", false);
    }
    ImGui::SameLine();
    if (ToolbarButton("Import YAML")) {
        std::string message;
        const bool ok = state.ImportYamlFile(CVarGetString(CVAR_ARCHIPELIA_YAML_PATH, ""), message);
        SetStatus(message, !ok);
    }
    ImGui::SameLine();
    if (ToolbarButton("Export YAML")) {
        std::string message;
        const bool ok = state.ExportYamlFile(CVarGetString(CVAR_ARCHIPELIA_YAML_PATH, ""), message);
        SetStatus(message, !ok);
    }
}

static void DrawYamlFileRow(OptionsState& state) {
    const std::string defaultPath = Ship::Context::GetPathRelativeToAppDirectory("archipelia/player.yaml");
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("YAML file");
    ImGui::SameLine();
    CVarInputString("##ArchipeliaYamlPath", CVAR_ARCHIPELIA_YAML_PATH,
                    InputOptions()
                        .Color(THEME_COLOR)
                        .DefaultValue(defaultPath)
                        .Size(ImVec2(ImGui::GetFontSize() * 30, 0))
                        .Tooltip("The file used by Import YAML and Export YAML. Export creates its folder.")
                        .LabelPosition(LabelPositions::None));
    ImGui::SameLine();
    if (ToolbarButton("Copy YAML")) {
        std::string text;
        std::string message;
        if (state.ExportYamlText(text, message)) {
            ImGui::SetClipboardText(text.c_str());
            SetStatus("The YAML is on the clipboard.", false);
        } else {
            SetStatus(message, true);
        }
    }
    ImGui::SameLine();
    if (ToolbarButton("Paste YAML")) {
        const char* clip = ImGui::GetClipboardText();
        std::string message;
        const bool ok = state.ImportYamlText(clip == nullptr ? "" : clip, message);
        SetStatus(message, !ok);
    }
}

static void DrawStatus() {
    if (sStatus.empty()) {
        return;
    }
    const ImVec4 color = sStatusIsError ? ImVec4(1.0f, 0.4f, 0.4f, 1.0f) : ImVec4(0.6f, 0.9f, 0.6f, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextWrapped("%s", sStatus.c_str());
    ImGui::PopStyleColor();
}

static void DrawGroup(const std::string& name, bool startCollapsed, const std::vector<std::string>& keys,
                      OptionsState& state) {
    ImGui::SetNextItemOpen(!startCollapsed, ImGuiCond_Once);
    PushStyleHeader(THEME_COLOR);
    const bool open = ImGui::CollapsingHeader((name + "##ArchipeliaGroup").c_str());
    PopStyleHeader();
    if (!open) {
        return;
    }
    ImGui::Indent();
    for (const std::string& key : keys) {
        const OptionDef* def = state.Schema().Find(key);
        if (def == nullptr) {
            continue;
        }
        ImGui::BeginDisabled(def->locked);
        DrawOptionWidget(*def, state);
        ImGui::EndDisabled();
    }
    ImGui::Unindent();
}

// Every option shows up: those no group names go in a last group of their own.
static void DrawGroups(OptionsState& state) {
    std::set<std::string> grouped;
    for (const OptionGroup& group : state.Schema().Groups()) {
        grouped.insert(group.options.begin(), group.options.end());
        DrawGroup(group.name, group.startCollapsed, group.options, state);
    }
    std::vector<std::string> rest;
    for (const OptionDef& def : state.Schema().Options()) {
        if (!grouped.contains(def.key)) {
            rest.push_back(def.key);
        }
    }
    if (!rest.empty()) {
        DrawGroup(state.Schema().Groups().empty() ? "Options" : "Other options", false, rest, state);
    }
}

static void DrawPreview(OptionsState& state) {
    static std::string text;
    const PlayerYamlResult& result = state.Preview();
    const std::string shown = result.ok ? result.text : "# This YAML cannot be written yet:\n# " + result.ErrorText();
    if (text != shown) {
        text = shown;
    }
    ImGui::Spacing();
    ImGui::SeparatorText("YAML preview");
    InputMultiline("##ArchipeliaYamlPreview", text, ImVec2(-1, ImGui::GetTextLineHeight() * 18), true, true);
}

static void DrawSchemaMissing(OptionsState& state) {
    ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "The Archipelia options are not available.");
    ImGui::TextWrapped("%s", state.LoadError().c_str());
    if (ToolbarButton("Try again")) {
        state.Reload();
    }
}

void DrawOptionsPanel() {
    OptionsState& state = OptionsState::Instance();
    state.EnsureLoaded();
    state.Tick();
    if (!state.Ready()) {
        DrawSchemaMissing(state);
        return;
    }
    DrawSlotName();
    DrawPresetRow(state);
    DrawYamlFileRow(state);
    DrawStatus();
    ImGui::Spacing();
    DrawGroups(state);
    DrawPreview(state);
}

} // namespace Archipelia
