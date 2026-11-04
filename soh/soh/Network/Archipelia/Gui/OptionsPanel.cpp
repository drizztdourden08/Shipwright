#include "OptionsPanel.h"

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

// How many ignored settings are named in the line before "and N more" (the tooltip lists them all).
static constexpr size_t kIgnoredShown = 6;

// The outcome of the last toolbar action, shown under the toolbar.
static std::string sStatus;
static bool sStatusIsError = false;

static void SetStatus(const std::string& message, bool isError) {
    sStatus = message;
    sStatusIsError = isError;
}

static bool ToolbarButton(const char* label, const char* tooltip = "") {
    return Button(label, ButtonOptions().Size(Sizes::Inline).Color(THEME_COLOR).Tooltip(tooltip));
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
    WrappedColored(kYellow, " Locked while you are in a lobby/room.");
    ImGui::Spacing();
}

// The game options are not drawn again here: the Randomizer tab is where they live. The button says so and jumps there
// (the same CVars SohGui::ShowRandomizerSettingsMenu sets; the menu is already open, so nothing else is needed).
// The player name lives in the Connect column (the same CVar).
static void DrawRandomizerLink() {
    if (ToolbarButton("Open Randomizer tab",
                      "The game options come from the Randomizer tab; the YAML takes them from there.")) {
        CVarSetString(CVAR_SETTING("Menu.ActiveHeader"), "Randomizer");
        CVarSetString(CVAR_SETTING("Menu.RandomizerSidebarSection"), "General");
    }
    WrappedDisabled("Every game option comes straight from the Randomizer tab: set them there. Below are only the "
                    "Archipelago options the Randomizer tab has no setting for, and the YAML tools.");
}

// The Randomizer settings the apworld cannot represent and that were changed: a seed made by Archipelago ignores them.
static void DrawIgnoredSettings(OptionsState& state) {
    const std::vector<std::string>& ignored = state.IgnoredSettings();
    if (ignored.empty()) {
        return;
    }
    std::string line;
    for (size_t i = 0; i < ignored.size() && i < kIgnoredShown; i++) {
        line += (i == 0 ? "" : ", ") + ignored[i];
    }
    if (ignored.size() > kIgnoredShown) {
        line += " and " + std::to_string(ignored.size() - kIgnoredShown) + " more";
    }
    ImGui::PushStyleColor(ImGuiCol_Text, kYellow);
    ImGui::TextWrapped("Left out of the YAML (no apworld option): %s", line.c_str());
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) {
        std::string all;
        for (const std::string& name : ignored) {
            all += (all.empty() ? "" : "\n") + name;
        }
        ImGui::SetTooltip("%s", all.c_str());
    }
}

// The rows nothing in the Randomizer tab feeds: item pool, ice traps, price ranges, Kakariko gate, enable all tricks...
static void DrawArchipelagoRows(OptionsState& state, bool locked) {
    const std::vector<std::string>& keys = state.ArchipelagoOnlyKeys();
    ImGui::BeginDisabled(locked);
    if (ToolbarButton("Reset", "Puts the options below back to their defaults. They have no Randomizer tab "
                               "counterpart.")) {
        state.ResetAll();
        SetStatus("The Archipelago options are back to their defaults.", false);
    }
    ImGui::EndDisabled();
    ImGui::BeginDisabled(locked);
    for (const std::string& key : keys) {
        const OptionDef* def = state.Schema().Find(key);
        if (def == nullptr) {
            continue;
        }
        ImGui::BeginDisabled(def->locked);
        DrawOptionWidget(*def, state);
        ImGui::EndDisabled();
    }
    ImGui::EndDisabled();
}

static void DrawYamlToolbar(OptionsState& state) {
    const std::string defaultPath = Ship::Context::GetPathRelativeToAppDirectory("archipelia/player.yaml");
    ImGui::SeparatorText("YAML");
    CVarInputString("##ArchipeliaYamlPath", CVAR_ARCHIPELIA_YAML_PATH,
                    InputOptions()
                        .Color(THEME_COLOR)
                        .DefaultValue(defaultPath)
                        .Tooltip("The file used by Import and Export. Export creates its folder.")
                        .LabelPosition(LabelPositions::None));
    if (ToolbarButton("Import", "Reads the options from the YAML file above.")) {
        std::string message;
        const bool ok = state.ImportYamlFile(CVarGetString(CVAR_ARCHIPELIA_YAML_PATH, ""), message);
        SetStatus(message, !ok);
    }
    ImGui::SameLine();
    if (ToolbarButton("Export", "Writes the YAML to the file above.")) {
        std::string message;
        const bool ok = state.ExportYamlFile(CVarGetString(CVAR_ARCHIPELIA_YAML_PATH, ""), message);
        SetStatus(message, !ok);
    }
    ImGui::SameLine();
    if (ToolbarButton("Copy", "Copies the YAML to the clipboard.")) {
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
    if (ToolbarButton("Paste", "Reads the options from the YAML on the clipboard.")) {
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

// Collapsed by default: the YAML is the Randomizer tab's settings plus the rows above, exactly what Join sends.
static void DrawPreview(OptionsState& state) {
    PushStyleHeader(THEME_COLOR);
    const bool open = ImGui::CollapsingHeader("YAML preview###ArchipeliaYamlPreviewHeader");
    PopStyleHeader();
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Live: this is what Join sends.");
    }
    if (!open) {
        return;
    }
    static std::string text;
    const PlayerYamlResult& result = state.Preview();
    const std::string shown = result.ok ? result.text : "# This YAML cannot be written yet:\n# " + result.ErrorText();
    if (text != shown) {
        text = shown;
    }
    InputMultiline("##ArchipeliaYamlPreview", text, ImVec2(-1, ImGui::GetTextLineHeightWithSpacing() * 20.0f), true,
                   true);
}

static void DrawSchemaMissing(OptionsState& state) {
    WrappedColored(kRed, "The Archipelia options are not available.");
    ImGui::TextWrapped("%s", state.LoadError().c_str());
    if (ToolbarButton("Try again")) {
        state.Reload();
    }
}

void DrawArchipelagoOptions() {
    OptionsState& state = OptionsState::Instance();
    state.EnsureLoaded();
    state.Tick();
    if (!state.Ready()) {
        DrawSchemaMissing(state);
        return;
    }
    const bool locked = OptionsLocked();
    if (locked) {
        DrawLockedBanner();
    }
    DrawRandomizerLink();
    DrawIgnoredSettings(state);
    ImGui::Spacing();
    DrawArchipelagoRows(state, locked);
    ImGui::Spacing();
    ImGui::BeginDisabled(locked);
    DrawYamlToolbar(state);
    ImGui::EndDisabled();
    DrawStatus();
    ImGui::Spacing();
    DrawPreview(state);
}

} // namespace Archipelia
