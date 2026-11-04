#include "OptionsPanel.h"

#include <algorithm>
#include <string>
#include <vector>

#include <imgui.h>
#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>
#include <ship/window/gui/Gui.h>

#include "soh/Network/Archipelia/ArchipeliaService.h"
#include "soh/Network/Archipelia/Gui/GuiText.h"
#include "soh/Network/Archipelia/Gui/OptionsState.h"
#include "soh/Network/Archipelia/Gui/OptionsWidgets.h"
#include "soh/Network/Archipelia/Gui/PageLayout.h"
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
// The player name lives in the config panel at the top of the page (the same CVar).
static void DrawRandomizerLink() {
    WrappedDisabled("Every game option comes straight from the Randomizer tab: set them there. The two columns on "
                    "the right are only the Archipelago options the Randomizer tab has no setting for.");
    if (ToolbarButton("Open Randomizer tab",
                      "The game options come from the Randomizer tab; the YAML takes them from there.")) {
        CVarSetString(CVAR_SETTING("Menu.ActiveHeader"), "Randomizer");
        CVarSetString(CVAR_SETTING("Menu.RandomizerSidebarSection"), "General");
    }
}

// The Randomizer settings the apworld cannot represent and that were changed: a seed made by Archipelago ignores them.
// One short line; the tooltip names them all.
static void DrawIgnoredSettings(OptionsState& state) {
    const std::vector<std::string>& ignored = state.IgnoredSettings();
    if (ignored.empty()) {
        return;
    }
    WrappedColored(kYellow, "%d Randomizer %s left out of the YAML (no apworld option).", static_cast<int>(ignored.size()),
                   ignored.size() == 1 ? "setting is" : "settings are");
    if (ImGui::IsItemHovered()) {
        std::string all = "Left out of the YAML:";
        for (const std::string& name : ignored) {
            all += "\n" + name;
        }
        WrappedTooltip(all);
    }
}

// The Archipelago-only rows by concern, in the order shown. The rows nothing in the Randomizer tab feeds: item pool, ice
// traps, price ranges, Kakariko gate, enable all tricks... A key of the schema that is in no group lands in "Other", so
// a new row still shows.
struct PageGroup {
    const char* title;
    std::vector<const char*> keys;
};

static const std::vector<PageGroup> kLeftGroups = {
    { "World", { "kakariko_gate", "complete_mask_quest" } },
    { "Logic", { "enable_all_tricks" } },
    { "Item pool & traps", { "item_pool", "ice_trap_count", "ice_trap_filler_replacement" } },
};

static const std::vector<PageGroup> kRightGroups = {
    { "Prices",
      { "shuffle_shops_minimum_price", "shuffle_shops_maximum_price", "shop_affordable_prices",
        "shuffle_scrubs_minimum_price", "shuffle_scrubs_maximum_price", "scrub_affordable_prices",
        "shuffle_merchants_minimum_price", "shuffle_merchants_maximum_price", "merchant_affordable_prices" } },
};

// One titled group: only the keys that are Archipelago-only rows of the loaded schema. Nothing at all when none is.
static void DrawGroup(OptionsState& state, const char* title, const std::vector<std::string>& keys) {
    std::vector<const OptionDef*> defs;
    for (const std::string& key : keys) {
        const std::vector<std::string>& apOnly = state.ArchipelagoOnlyKeys();
        const OptionDef* def = state.Schema().Find(key);
        if (def != nullptr && std::find(apOnly.begin(), apOnly.end(), key) != apOnly.end()) {
            defs.push_back(def);
        }
    }
    if (defs.empty()) {
        return;
    }
    ImGui::SeparatorText(title);
    for (const OptionDef* def : defs) {
        ImGui::BeginDisabled(def->locked);
        DrawOptionWidget(*def, state);
        ImGui::EndDisabled();
    }
}

static void DrawGroups(OptionsState& state, const std::vector<PageGroup>& groups) {
    for (const PageGroup& group : groups) {
        DrawGroup(state, group.title, std::vector<std::string>(group.keys.begin(), group.keys.end()));
    }
}

// The Archipelago-only keys that no group names.
static std::vector<std::string> OtherKeys(OptionsState& state) {
    std::vector<std::string> other;
    for (const std::string& key : state.ArchipelagoOnlyKeys()) {
        bool grouped = false;
        for (const std::vector<PageGroup>* groups : { &kLeftGroups, &kRightGroups }) {
            for (const PageGroup& group : *groups) {
                for (const char* groupedKey : group.keys) {
                    grouped |= key == groupedKey;
                }
            }
        }
        if (!grouped) {
            other.push_back(key);
        }
    }
    return other;
}

// A toolbar button on the same line as the one before when it fits in the column, else on the next line.
static bool WrappingToolbarButton(const char* label, const char* tooltip) {
    const float regionRight = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + InlineButtonWidth(label) <= regionRight) {
        ImGui::SameLine();
    }
    return ToolbarButton(label, tooltip);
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
    if (WrappingToolbarButton("Export", "Writes the YAML to the file above.")) {
        std::string message;
        const bool ok = state.ExportYamlFile(CVarGetString(CVAR_ARCHIPELIA_YAML_PATH, ""), message);
        SetStatus(message, !ok);
    }
    if (WrappingToolbarButton("Copy", "Copies the YAML to the clipboard.")) {
        std::string text;
        std::string message;
        if (state.ExportYamlText(text, message)) {
            ImGui::SetClipboardText(text.c_str());
            SetStatus("The YAML is on the clipboard.", false);
        } else {
            SetStatus(message, true);
        }
    }
    if (WrappingToolbarButton("Paste", "Reads the options from the YAML on the clipboard.")) {
        const char* clip = ImGui::GetClipboardText();
        std::string message;
        const bool ok = state.ImportYamlText(clip == nullptr ? "" : clip, message);
        SetStatus(message, !ok);
    }
    if (WrappingToolbarButton("Reset", "Puts the Archipelago options (the two columns on the right) back to their "
                                       "defaults. They have no Randomizer tab counterpart.")) {
        state.ResetAll();
        SetStatus("The Archipelago options are back to their defaults.", false);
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

// Collapsed by default: the YAML is the Randomizer tab's settings plus the Archipelago rows, exactly what Join sends.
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

// Frames left in which the page keeps scrolling the section header to the top (the section may have just opened, and
// the scroll range only grows once its content has been laid out).
static int sScrollFrames = 0;

bool OptionsSectionOpen() {
    return CVarGetInteger(CVAR_ARCHIPELIA_OPTIONS_OPEN, 0) != 0;
}

void SetOptionsSectionOpen(bool open) {
    CVarSetInteger(CVAR_ARCHIPELIA_OPTIONS_OPEN, open ? 1 : 0);
}

void ScrollToOptionsSection() {
    sScrollFrames = 8;
}

// The three columns of the open section: the explanation and the YAML tools, then the Archipelago-only rows by concern.
static void DrawColumns(OptionsState& state, bool locked) {
    if (!ImGui::BeginTable("##ApOptionsColumns", 3, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_BordersInnerV)) {
        return;
    }
    ImGui::TableNextRow();

    ImGui::TableNextColumn();
    DrawRandomizerLink();
    DrawIgnoredSettings(state);
    ImGui::BeginDisabled(locked);
    DrawYamlToolbar(state);
    ImGui::EndDisabled();
    DrawStatus();
    ImGui::Spacing();
    DrawPreview(state);

    ImGui::TableNextColumn();
    ImGui::BeginDisabled(locked);
    DrawGroups(state, kLeftGroups);
    ImGui::EndDisabled();

    ImGui::TableNextColumn();
    ImGui::BeginDisabled(locked);
    DrawGroups(state, kRightGroups);
    DrawGroup(state, "Other", OtherKeys(state));
    ImGui::EndDisabled();

    ImGui::EndTable();
}

void DrawArchipelagoOptions() {
    OptionsState& state = OptionsState::Instance();
    state.EnsureLoaded();
    state.Tick();

    // The header is the open/closed switch; the choice is remembered in a CVar (closed by default).
    const bool wasOpen = OptionsSectionOpen();
    ImGui::SetNextItemOpen(wasOpen, ImGuiCond_Always);
    PushStyleHeader(THEME_COLOR);
    const bool open = ImGui::CollapsingHeader("Archipelago options###ArchipeliaOptionsHeader");
    PopStyleHeader();
    if (open != wasOpen) {
        SetOptionsSectionOpen(open);
        Ship::Context::GetRawInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
    }
    if (sScrollFrames > 0) {
        sScrollFrames--;
        if (open) {
            ImGui::SetScrollHereY(0.0f);
        }
    }
    if (!open) {
        return;
    }

    if (!state.Ready()) {
        DrawSchemaMissing(state);
        return;
    }
    const bool locked = OptionsLocked();
    if (locked) {
        DrawLockedBanner();
    }
    DrawColumns(state, locked);
}

} // namespace Archipelia
