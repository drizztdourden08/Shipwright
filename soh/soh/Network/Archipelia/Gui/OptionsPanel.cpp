#include "OptionsPanel.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>
#include <string>
#include <vector>

#include <imgui.h>
#include <ship/Context.h>

#include "soh/Network/Archipelia/ArchipeliaService.h"
#include "soh/Network/Archipelia/Gui/GuiText.h"
#include "soh/Network/Archipelia/Gui/OptionsState.h"
#include "soh/Network/Archipelia/Gui/OptionsWidgets.h"
#include "soh/Network/Archipelia/Lobby/LobbyMode.h"
#include "soh/Network/Archipelia/Options/OptionsCVars.h"
#include "soh/SohGui/SohGui.hpp"
#include "soh/SohGui/UIWidgets.hpp"

namespace Archipelia {

using namespace UIWidgets;

static const ImVec4 kYellow(0.95f, 0.85f, 0.30f, 1.0f);
static const ImVec4 kRed(1.0f, 0.4f, 0.4f, 1.0f);
static const ImVec4 kGreen(0.6f, 0.9f, 0.6f, 1.0f);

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

// The options are what the lobby or the room was made from, so they stay as they are while one is going.
static bool OptionsLocked() {
    const Status status = ArchipeliaService::GetInstance().GetStatus();
    if (status == Status::Connecting || status == Status::Connected) {
        return true;
    }
    const Lobby::LobbyPhase phase = Lobby::LobbyMode::State().phase;
    return phase != Lobby::LobbyPhase::Idle && phase != Lobby::LobbyPhase::Failed;
}

static void DrawLockedBanner() {
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImGui::GetWindowDrawList()->AddRectFilled(start, ImVec2(start.x + width, start.y + ImGui::GetFrameHeight()),
                                              IM_COL32(150, 110, 0, 70), 4.0f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(kYellow, " Options are locked while you are in a lobby/room.");
    ImGui::SameLine();
    ImGui::TextDisabled("Leave the lobby or disconnect to edit them.");
    ImGui::Spacing();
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

// The combo shows the preset the values are equal to ("Custom" after a change). A pick waits for Load preset.
static void DrawPresetRow(OptionsState& state) {
    static int32_t pending = -1;
    static uint32_t seenRevision = 0;
    if (seenRevision != state.Revision()) {
        seenRevision = state.Revision();
        pending = -1;
    }
    const std::vector<Preset>& presets = state.Schema().Presets();
    pending = pending < static_cast<int32_t>(presets.size()) ? pending : -1;
    const std::string& applied = state.PresetLabel();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Preset:");
    ImGui::SameLine();
    if (presets.empty()) {
        ImGui::TextDisabled("(none)");
    } else {
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
        PushStyleCombobox(THEME_COLOR);
        if (ImGui::BeginCombo("##ArchipeliaPreset", (pending >= 0 ? presets[pending].name : applied).c_str())) {
            for (int32_t i = 0; i < static_cast<int32_t>(presets.size()); i++) {
                const bool selected = pending >= 0 ? pending == i : presets[i].name == applied;
                if (ImGui::Selectable((presets[i].name + "##preset" + std::to_string(i)).c_str(), selected)) {
                    pending = i;
                }
            }
            ImGui::EndCombo();
        }
        PopStyleCombobox();
    }
    ImGui::SameLine();
    ButtonOptions load = ButtonOptions().Size(Sizes::Inline).Color(THEME_COLOR);
    load.disabled = pending < 0;
    load.disabledTooltip = "Pick a preset in the list first.";
    if (Button("Load preset", load) && pending >= 0) {
        std::string message;
        const bool ok = state.ApplyPreset(presets[pending].name, message);
        SetStatus(message, !ok);
        pending = -1;
    }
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
    ImGui::PushStyleColor(ImGuiCol_Text, sStatusIsError ? kRed : kGreen);
    ImGui::TextWrapped("%s", sStatus.c_str());
    ImGui::PopStyleColor();
}

static std::string Lowered(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

static bool Matches(const OptionDef& def, const std::string& needle) {
    return needle.empty() || Lowered(def.key).find(needle) != std::string::npos ||
           Lowered(def.displayName).find(needle) != std::string::npos ||
           Lowered(def.description).find(needle) != std::string::npos;
}

// The groups of the meta file; every option no group names goes in a last group of its own, so each one shows.
static std::vector<OptionGroup> AllGroups(const OptionSchema& schema) {
    std::vector<OptionGroup> groups = schema.Groups();
    std::set<std::string> grouped;
    for (const OptionGroup& group : groups) {
        grouped.insert(group.options.begin(), group.options.end());
    }
    OptionGroup rest;
    rest.name = groups.empty() ? "Options" : "Other options";
    for (const OptionDef& def : schema.Options()) {
        if (!grouped.contains(def.key)) {
            rest.options.push_back(def.key);
        }
    }
    if (!rest.options.empty()) {
        groups.push_back(rest);
    }
    return groups;
}

static void DrawGroup(const OptionGroup& group, const std::string& needle, bool locked, OptionsState& state) {
    std::vector<const OptionDef*> shown;
    for (const std::string& key : group.options) {
        const OptionDef* def = state.Schema().Find(key);
        if (def != nullptr && Matches(*def, needle)) {
            shown.push_back(def);
        }
    }
    if (shown.empty()) {
        return;
    }
    ImGui::SetNextItemOpen(needle.empty() ? !group.startCollapsed : true, needle.empty() ? ImGuiCond_Once : ImGuiCond_Always);
    PushStyleHeader(THEME_COLOR);
    const bool open = ImGui::CollapsingHeader(
        (group.name + " (" + std::to_string(shown.size()) + ")###ArchipeliaGroup" + group.name).c_str());
    PopStyleHeader();
    if (!open) {
        return;
    }
    ImGui::Indent();
    ImGui::BeginDisabled(locked);
    for (const OptionDef* def : shown) {
        ImGui::BeginDisabled(def->locked);
        DrawOptionWidget(*def, state);
        ImGui::EndDisabled();
    }
    ImGui::EndDisabled();
    ImGui::Unindent();
}

static void DrawOptionList(const std::vector<OptionGroup>& groups, const std::string& needle, bool locked,
                           OptionsState& state) {
    bool any = false;
    for (const OptionGroup& group : groups) {
        for (const std::string& key : group.options) {
            const OptionDef* def = state.Schema().Find(key);
            any = any || (def != nullptr && Matches(*def, needle));
        }
        DrawGroup(group, needle, locked, state);
    }
    if (!any) {
        ImGui::TextDisabled("No option matches \"%s\".", needle.c_str());
    }
}

static void DrawPreview(OptionsState& state, float height) {
    static std::string text;
    const PlayerYamlResult& result = state.Preview();
    const std::string shown = result.ok ? result.text : "# This YAML cannot be written yet:\n# " + result.ErrorText();
    if (text != shown) {
        text = shown;
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("YAML preview");
    ImGui::SameLine();
    ImGui::TextDisabled("live, this is what Join sends");
    InputMultiline("##ArchipeliaYamlPreview", text, ImVec2(-1, height > 0.0f ? height : ImGui::GetContentRegionAvail().y),
                   true, true);
}

// "World 157 options, 11 groups" on the left, the filter box on the right.
static void DrawHeaderLine(const OptionSchema& schema, size_t groupCount, std::string& filter) {
    ImGui::AlignTextToFramePadding();
    ImGui::Text("World %zu options, %zu groups", schema.Options().size(), groupCount);
    ImGui::SameLine();
    ImGui::TextDisabled("%s", schema.WorldVersion().empty() ? schema.Game().c_str()
                                                           : (schema.Game() + " " + schema.WorldVersion()).c_str());
    const float width = ImGui::GetFontSize() * 14.0f;
    const float target = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - width;
    ImGui::SameLine();
    if (target > ImGui::GetCursorPosX()) {
        ImGui::SetCursorPosX(target);
    }
    InputOptions options = InputOptions().Color(THEME_COLOR).Size(ImVec2(width, 0));
    options.placeholder = "Filter options";
    options.labelPosition = LabelPositions::None;
    InputString("##ArchipeliaOptionFilter", &filter, options);
}

static void DrawSchemaMissing(OptionsState& state) {
    ImGui::TextColored(kRed, "The Archipelia options are not available.");
    ImGui::TextWrapped("%s", state.LoadError().c_str());
    if (ToolbarButton("Try again")) {
        state.Reload();
    }
}

// Two columns when the page is wide enough: the options on the left, the YAML they make on the right, both of a
// fixed height so the page does not jump. Narrow pages stack them.
static void DrawBody(OptionsState& state, const std::vector<OptionGroup>& groups, const std::string& needle,
                     bool locked) {
    const float lineHeight = ImGui::GetTextLineHeightWithSpacing();
    const float avail = ImGui::GetContentRegionAvail().x;
    const float height = std::clamp(ImGui::GetContentRegionAvail().y, lineHeight * 20.0f, lineHeight * 32.0f);
    if (avail >= ImGui::GetFontSize() * 50.0f) {
        if (ImGui::BeginChild("##ArchipeliaOptionList", ImVec2(std::floor(avail * 0.56f), height), true)) {
            DrawOptionList(groups, needle, locked, state);
        }
        ImGui::EndChild();
        ImGui::SameLine();
        if (ImGui::BeginChild("##ArchipeliaOptionPreview", ImVec2(0, height), true)) {
            DrawPreview(state, 0.0f);
        }
        ImGui::EndChild();
        return;
    }
    if (ImGui::BeginChild("##ArchipeliaOptionList", ImVec2(0, height), true)) {
        DrawOptionList(groups, needle, locked, state);
    }
    ImGui::EndChild();
    ImGui::Spacing();
    DrawPreview(state, lineHeight * 14.0f);
}

void DrawOptionsPanel() {
    OptionsState& state = OptionsState::Instance();
    state.EnsureLoaded();
    state.Tick();
    if (!state.Ready()) {
        DrawSchemaMissing(state);
        return;
    }
    static std::string filter;
    const bool locked = OptionsLocked();
    if (locked) {
        DrawLockedBanner();
    }
    ImGui::BeginDisabled(locked);
    DrawSlotName();
    DrawPresetRow(state);
    DrawYamlFileRow(state);
    ImGui::EndDisabled();
    DrawStatus();
    ImGui::Spacing();

    const std::vector<OptionGroup> groups = AllGroups(state.Schema());
    DrawHeaderLine(state.Schema(), groups.size(), filter);
    ImGui::Spacing();
    DrawBody(state, groups, Lowered(filter), locked);
}

} // namespace Archipelia
