#include "ApServerPanel.h"

#include <string>
#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>
#include <ship/window/gui/Gui.h>

#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Network/Archipelia/Archipelago/ApClient.h"
#include "soh/Network/Archipelia/Archipelago/ApFileSelect.h"
#include "soh/Network/Archipelia/ArchipeliaService.h"
#include "soh/Network/Archipelia/Gui/ApConsoleWindow.h"
#include "soh/Network/Archipelia/Gui/ApHintWindow.h"
#include "soh/Network/Archipelia/Gui/ApStatusOverlay.h"
#include "soh/Network/Archipelia/Options/ApCVars.h"
#include "soh/SohGui/SohGui.hpp"
#include "soh/SohGui/UIWidgets.hpp"

namespace Archipelia {

using namespace UIWidgets;

namespace {

const ImVec4 kGreen(0.30f, 0.90f, 0.35f, 1.0f);
const ImVec4 kYellow(0.95f, 0.85f, 0.30f, 1.0f);
const ImVec4 kRed(0.95f, 0.30f, 0.30f, 1.0f);

// A text box that follows its CVar-backed value unless it is being typed in.
struct FieldState {
    std::string text;
    std::string synced;
};

void Follow(FieldState& field, const std::string& stored) {
    if (field.synced != stored && !ImGui::IsAnyItemActive()) {
        field.text = stored;
        field.synced = stored;
    }
}

// Draws "label above, box below". The caller applies the edit. Returns true when the text changed.
bool DrawField(const char* label, const char* id, FieldState& field, bool secret, bool disabled, const char* hint) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    InputOptions options = InputOptions().Color(THEME_COLOR).Size(ImVec2(ImGui::GetFontSize() * 20.0f, 0));
    options.disabled = disabled;
    options.secret = secret;
    options.placeholder = hint;
    if (InputString(id, &field.text, options)) {
        field.synced = field.text;
        return true;
    }
    return false;
}

void DrawStatusLine(ArchipeliaService& service) {
    const ApClient& client = ApClient::GetInstance();
    ImGui::AlignTextToFramePadding();
    switch (service.GetStatus()) {
        case Status::Connecting:
            ImGui::TextColored(kYellow, "Status: Connecting...");
            break;
        case Status::Connected:
            if (client.IsSnapshotReady()) {
                ImGui::TextColored(kGreen, "Status: Connected as %s (team %d, slot %d)",
                                   client.GetSnapshot().slotName.c_str(), client.GetTeam(), client.GetSlot());
            } else {
                ImGui::TextColored(kYellow, "Status: Connected, loading room data...");
            }
            break;
        case Status::Failed: {
            const std::string error = service.GetLastError();
            ImGui::TextColored(kRed, "Status: Connection failed");
            if (!error.empty()) {
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextColored(kRed, "%s", error.c_str());
                ImGui::PopTextWrapPos();
            }
            break;
        }
        case Status::Disconnected:
        default:
            ImGui::TextDisabled("Status: Not connected");
            break;
    }
}

void DrawWindowButtons() {
    const WindowButtonOptions options = WindowButtonOptions().Color(THEME_COLOR);
    if (auto window = GetApHintWindow()) {
        WindowButton("Hints##ApHintsButton", CVAR_AP_WINDOW_HINTS, window, options);
        ImGui::SameLine();
    }
    if (auto window = GetApConsoleWindow()) {
        WindowButton("Console##ApConsoleButton", CVAR_AP_WINDOW_CONSOLE, window, options);
        ImGui::SameLine();
    }
    if (auto window = GetApStatusOverlay()) {
        WindowButton("Status overlay##ApStatusButton", CVAR_AP_WINDOW_STATUS, window, options);
    }
    ImGui::NewLine();
}

} // namespace

// The seed step of the human flow: "Prepare seed", then File Select. A ready snapshot is turned into a seed by hand;
// the prepared seed stays usable on File Select (ApFileSelect.cpp) while the player creates a Randomizer file.
void DrawSeedBanner() {
    if (ApSave::IsBound()) {
        return;
    }
    const ApClient& client = ApClient::GetInstance();
    static std::string sBuildError;
    const bool pending = ApSeedBuilder::HasPending();
    if (pending && ApFileSelect::PendingSeedIsActive()) {
        ImGui::PushStyleColor(ImGuiCol_Text, kGreen);
        ImGui::TextWrapped("Seed ready. Go to the file select screen, pick an empty file, choose the Randomizer "
                           "quest and select Start Randomizer. The new file plays this room.");
        ImGui::PopStyleColor();
        return;
    }
    if (pending) {
        ImGui::PushStyleColor(ImGuiCol_Text, kYellow);
        ImGui::TextWrapped("Another randomizer seed replaced the prepared one. Prepare it again to play this room.");
        ImGui::PopStyleColor();
    } else if (!client.IsSnapshotReady()) {
        return;
    }
    if (GameInteractor::IsSaveLoaded()) {
        ImGui::TextDisabled("Return to the file select screen to prepare a new seed.");
        return;
    }
    const char* label = pending ? "Prepare seed again##ApPrepareSeed" : "Prepare seed##ApPrepareSeed";
    if (Button(label, ButtonOptions().Size(Sizes::Inline).Color(THEME_COLOR))) {
        sBuildError.clear();
        // The connected room when there is one, otherwise the room the pending seed came from.
        const ApSnapshot& snapshot =
            client.IsSnapshotReady() ? client.GetSnapshot() : *ApSeedBuilder::PendingSnapshot();
        if (!ApSeedBuilder::Build(snapshot, &sBuildError) && sBuildError.empty()) {
            sBuildError = "The room data could not be turned into a seed.";
        }
    }
    if (!sBuildError.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(kRed, "%s", sBuildError.c_str());
        ImGui::PopTextWrapPos();
    }
}

void DrawServerPanel() {
    ArchipeliaService& service = ArchipeliaService::GetInstance();
    const Status status = service.GetStatus();
    const bool active = status == Status::Connecting || status == Status::Connected;

    static FieldState sAddress;
    static FieldState sSlot;
    static FieldState sPassword;

    // The slot name is the Options page CVar (the YAML name); the service reads and writes that one.
    Follow(sAddress, service.GetAddress());
    Follow(sSlot, service.GetSlotName());
    Follow(sPassword, service.GetPassword());

    if (DrawField("Address", "##ApAddress", sAddress, false, active, AP_DEFAULT_SERVER_ADDRESS)) {
        service.SetAddress(sAddress.text);
    }
    if (DrawField("Slot name", "##ApSlotName", sSlot, false, active, "Player name in the room")) {
        service.SetSlotName(sSlot.text);
    }
    if (DrawField("Password", "##ApPassword", sPassword, true, active, "Leave empty if the room has none")) {
        service.SetPassword(sPassword.text);
    }

    ImGui::AlignTextToFramePadding();
    ImGui::Text("Bound to save: %s", ApSave::IsBound() ? "Yes" : "No");
    ImGui::Separator();

    DrawStatusLine(service);
    DrawSeedBanner();
    Spacer(4.0f);

    if (active) {
        if (Button("Disconnect##ApDisconnect", ButtonOptions().Size(Sizes::Inline).Color(Colors::Red))) {
            service.Disconnect();
        }
    } else {
        ButtonOptions connect = ButtonOptions().Size(Sizes::Inline).Color(THEME_COLOR);
        connect.disabled = sAddress.text.empty() || sSlot.text.empty();
        connect.disabledTooltip = "Enter an address and a slot name first.";
        if (Button("Connect##ApConnect", connect)) {
            service.Connect();
        }
    }
    ImGui::SameLine();
    DrawWindowButtons();

    ImGui::Separator();
    if (CVarCheckbox("Death Link##ApDeathLink", CVAR_AP_DEATH_LINK,
                     CheckboxOptions()
                         .Tooltip("Die when another player with Death Link dies, and make them die when you do.")
                         .Color(THEME_COLOR))) {
        ApClient::GetInstance().SetDeathLink(CVarGetInteger(CVAR_AP_DEATH_LINK, 0) != 0);
    }
    CVarCheckbox("Instant receive##ApInstantReceive", CVAR_AP_INSTANT_RECEIVE,
                 CheckboxOptions().Tooltip("Skip the get-item animation for items sent by other players.")
                     .Color(THEME_COLOR));
    CVarCheckbox("Reconnect when a bound file loads##ApAutoConnect", CVAR_AP_AUTO_CONNECT,
                 CheckboxOptions().DefaultValue(true).Color(THEME_COLOR));
    CVarCheckbox("Console shows only my events##ApLimitConsole", CVAR_AP_LIMIT_CONSOLE,
                 CheckboxOptions().Tooltip("Hide the lines about other players' items and chat.").Color(THEME_COLOR));
}

} // namespace Archipelia
