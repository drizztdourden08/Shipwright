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

// The game options are not drawn again here: the Randomizer tab is where they live. This line says so and jumps there
// (the same CVars SohGui::ShowRandomizerSettingsMenu sets; the menu is already open, so nothing else is needed).
static void DrawRandomizerLink() {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Game options come from the Randomizer tab.");
    ImGui::SameLine();
    if (ToolbarButton("Open Randomizer tab")) {
        CVarSetString(CVAR_SETTING("Menu.ActiveHeader"), "Randomizer");
        CVarSetString(CVAR_SETTING("Menu.RandomizerSidebarSection"), "General");
    }
}

// The Randomizer settings the apworld cannot represent and that were changed: a seed made by Archipelago ignores them.
static void DrawIgnoredSettings(OptionsState& state) {
    const std::vector<std::string>& ignored = state.IgnoredSettings();
    if (ignored.empty()) {
        ImGui::TextDisabled("Every Randomizer setting you changed is part of the YAML.");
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
    ImGui::TextWrapped("Not used by Archipelago (the apworld has no such option, so the YAML leaves them out): %s",
                       line.c_str());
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
    ImGui::AlignTextToFramePadding();
    ImGui::Text("Archipelago options (%zu)", keys.size());
    ImGui::SameLine();
    ImGui::TextDisabled("these have no Randomizer tab counterpart");
    ImGui::SameLine();
    ImGui::BeginDisabled(locked);
    if (ToolbarButton("Reset")) {
        state.ResetAll();
        SetStatus("The Archipelago options are back to their defaults.", false);
    }
    ImGui::EndDisabled();
    ImGui::Indent();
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
    ImGui::Unindent();
}

static void DrawYamlToolbar(OptionsState& state) {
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

// Collapsed by default: the YAML is the Randomizer tab's settings plus the rows above, exactly what Join sends.
static void DrawPreview(OptionsState& state) {
    PushStyleHeader(THEME_COLOR);
    const bool open = ImGui::CollapsingHeader("YAML preview###ArchipeliaYamlPreviewHeader");
    PopStyleHeader();
    if (!open) {
        return;
    }
    static std::string text;
    const PlayerYamlResult& result = state.Preview();
    const std::string shown = result.ok ? result.text : "# This YAML cannot be written yet:\n# " + result.ErrorText();
    if (text != shown) {
        text = shown;
    }
    ImGui::TextDisabled("live, this is what Join sends");
    InputMultiline("##ArchipeliaYamlPreview", text, ImVec2(-1, ImGui::GetTextLineHeightWithSpacing() * 20.0f), true,
                   true);
}

static void DrawSchemaMissing(OptionsState& state) {
    ImGui::TextColored(kRed, "The Archipelia options are not available.");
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
    ImGui::BeginDisabled(locked);
    DrawSlotName();
    ImGui::EndDisabled();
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
