#include "ApServerPanel.h"

#include <string>
#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>
#include <ship/window/gui/Gui.h>

#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Network/Archipelia/Archipelago/ApAutoSeed.h"
#include "soh/Network/Archipelia/Archipelago/ApClient.h"
#include "soh/Network/Archipelia/Archipelago/ApFileSelect.h"
#include "soh/Network/Archipelia/ArchipeliaService.h"
#include "soh/Network/Archipelia/Gui/GuiText.h"
#include "soh/Network/Archipelia/Gui/ApConsoleWindow.h"
#include "soh/Network/Archipelia/Gui/ApHintWindow.h"
#include "soh/Network/Archipelia/Gui/ApStatusOverlay.h"
#include "soh/Network/Archipelia/Gui/LobbyConnectPanel.h"
#include "soh/Network/Archipelia/Gui/LobbySummary.h"
#include "soh/Network/Archipelia/Gui/OptionsPanel.h"
#include "soh/Network/Archipelia/Gui/PageLayout.h"
#include "soh/Network/Archipelia/Gui/PageSteps.h"
#include "soh/Network/Archipelia/Options/ApCVars.h"
#include "soh/SohGui/SohGui.hpp"
#include "soh/SohGui/UIWidgets.hpp"

extern "C" {
#include "variables.h"
}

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

// A row with the label on the left and the box at the right edge. The caller applies the edit. Returns true when the
// text changed.
bool DrawFieldRow(const char* label, const char* id, FieldState& field, bool secret, bool disabled, const char* hint) {
    const float width = RowInputWidth(label);
    BeginSpaceBetweenRow(label, width, 6.0f);
    if (PlaceholderInput(id, &field.text, width, hint, secret, disabled)) {
        field.synced = field.text;
        return true;
    }
    return false;
}

// "Connection  connected" with the state coloured, then what the room says about us or why it failed.
void DrawStatusLine(ArchipeliaService& service) {
    const ApClient& client = ApClient::GetInstance();
    ImGui::AlignTextToFramePadding();
    WrappedDisabled("Connection");
    ImGui::SameLine();
    switch (service.GetStatus()) {
        case Status::Connecting:
            WrappedColored(kYellow, "connecting...");
            break;
        case Status::Connected:
            if (client.IsSnapshotReady()) {
                WrappedColored(kGreen, "connected");
                WrappedDisabled("as %s (team %d, slot %d)", client.GetSnapshot().slotName.c_str(), client.GetTeam(),
                                    client.GetSlot());
            } else {
                WrappedColored(kGreen, "connected");
                ImGui::SameLine();
                WrappedDisabled("loading room data...");
            }
            break;
        case Status::Failed: {
            const std::string error = service.GetLastError();
            WrappedColored(kRed, "connection failed");
            if (!error.empty()) {
                ImGui::PushTextWrapPos(0.0f);
                WrappedColored(kRed, "%s", error.c_str());
                ImGui::PopTextWrapPos();
            }
            break;
        }
        case Status::Disconnected:
        default:
            WrappedDisabled("not connected");
            break;
    }
}

} // namespace

// Which save file this room is tied to. A bound file only plays its own room and slot.
void DrawBoundLine() {
    ImGui::AlignTextToFramePadding();
    if (ApSave::IsBound()) {
        WrappedColored(kGreen, "Bound to save File %d (this slot only)", static_cast<int>(gSaveContext.fileNum) + 1);
    } else {
        WrappedDisabled("Not bound to a save file");
    }
}

// The Hints, Console and Status overlay toggles on one row (the first one starts the row, the others follow it).
void DrawWindowButtons() {
    const WindowButtonOptions options = WindowButtonOptions().Color(THEME_COLOR);
    bool first = true;
    if (auto window = GetApHintWindow()) {
        WindowButton("Hints##ApHintsButton", CVAR_AP_WINDOW_HINTS, window, options);
        first = false;
    }
    if (auto window = GetApConsoleWindow()) {
        if (!first) {
            ImGui::SameLine();
        }
        WindowButton("Console##ApConsoleButton", CVAR_AP_WINDOW_CONSOLE, window, options);
        first = false;
    }
    if (auto window = GetApStatusOverlay()) {
        if (!first) {
            ImGui::SameLine();
        }
        WindowButton("Status overlay##ApStatusButton", CVAR_AP_WINDOW_STATUS, window, options);
    }
}

// The seed step: the room's seed is built by itself on File Select (Archipelago/ApAutoSeed.cpp), so this only says what
// to do next. The buttons are for the two cases where it did not happen: a build that failed, and a seed the player
// generated over the room's one (never rebuilt unless asked).
void DrawSeedBanner() {
    if (ApSave::IsBound()) {
        return;
    }
    const ApClient& client = ApClient::GetInstance();
    const bool pending = ApSeedBuilder::HasPending();
    if (pending && ApFileSelect::PendingSeedIsActive()) {
        ImGui::PushStyleColor(ImGuiCol_Text, kGreen);
        ImGui::TextWrapped("Seed ready. On the file select screen pick an empty file, choose the Randomizer quest and "
                           "Start Randomizer.");
        ImGui::PopStyleColor();
        return;
    }
    const std::string& error = ApAutoSeed::LastError();
    if (!error.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        WrappedColored(kRed, "The room's seed could not be built: %s", error.c_str());
        ImGui::PopTextWrapPos();
        if (Button("Try again##ApSeedAgain", ButtonOptions().Size(Sizes::Inline).Color(THEME_COLOR))) {
            ApAutoSeed::BuildAgain();
        }
        return;
    }
    if (pending) {
        WrappedColored(kYellow, "Another randomizer seed replaced the room's seed.");
        if (Button("Use the room's seed again##ApSeedAgain", ButtonOptions().Size(Sizes::Inline).Color(THEME_COLOR))) {
            ApAutoSeed::BuildAgain();
        }
    } else if (client.IsSnapshotReady()) {
        WrappedDisabled(GameInteractor::IsSaveLoaded() ? "Return to the file select screen: the room's seed is built there."
                                                       : "Building the room's seed...");
    }
}

static bool ServerActive() {
    const Status status = ArchipeliaService::GetInstance().GetStatus();
    return status == Status::Connecting || status == Status::Connected;
}

bool ServerInRoom() {
    return ArchipeliaService::GetInstance().GetStatus() == Status::Connected;
}

int ServerSessionStep() {
    switch (ArchipeliaService::GetInstance().GetStatus()) {
        case Status::Connecting:
            return 2;
        case Status::Connected:
            return 3;
        default:
            return 0;
    }
}

// The client toggles: shown on the Connect step and again while playing, so they stay reachable in the room.
static void DrawServerToggles() {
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

// The Connect step: the address and password (read-only while connecting), the name, and the client toggles.
void DrawServerJoinStep() {
    ArchipeliaService& service = ArchipeliaService::GetInstance();
    const bool active = ServerActive();

    static FieldState sAddress;
    static FieldState sPassword;

    Follow(sAddress, service.GetAddress());
    Follow(sPassword, service.GetPassword());

    if (DrawFieldRow("Address", "##ApAddress", sAddress, false, active, AP_DEFAULT_SERVER_ADDRESS)) {
        service.SetAddress(sAddress.text);
    }
    if (DrawFieldRow("Password", "##ApPassword", sPassword, true, active, "Leave empty if the room has none")) {
        service.SetPassword(sPassword.text);
    }
    DrawNameRow(active);

    ImGui::SeparatorText("Client");
    DrawServerToggles();
}

// Playing: the same layout as the lobby session (Host approval, Ready, Playing), with the Archipelago room itself.
void DrawServerSessionStep() {
    ArchipeliaService& service = ArchipeliaService::GetInstance();
    ServerInfo info;
    info.server = service.GetAddress();
    info.name = service.GetSlotName();
    DrawServerInformation(info);

    ImGui::SeparatorText("Status");
    DrawBoundLine();
    DrawSeedBanner();
    DrawPlayerList(nullptr);

    ImGui::SeparatorText("Client");
    DrawServerToggles();
    ImGui::SeparatorText("Windows");
    DrawWindowButtons();

    Spacer(4.0f);
    DrawOptionsReadOnly();
}

// The line under the container: the connection status on the left, Next: Connect / Connect / Disconnect on the right.
void DrawServerAction(int step) {
    ArchipeliaService& service = ArchipeliaService::GetInstance();
    const ImVec2 buttonSize(ActionButtonWidth(), 0.0f);
    if (!BeginActionLine("##ApServerAction", !ServerActive() && step != kStepOptions)) {
        return;
    }
    DrawStatusLine(service);
    NextActionCell();
    if (ServerActive()) {
        if (Button("Disconnect##ApDisconnect", ButtonOptions().Size(buttonSize).Color(Colors::Red))) {
            service.Disconnect();
            SetPreJoinStep(kStepJoin);
        }
    } else if (step == kStepOptions) {
        if (Button("Next: Connect##ApNext", ButtonOptions().Size(buttonSize).Color(THEME_COLOR))) {
            SetPreJoinStep(kStepJoin);
        }
    } else {
        // Highlighted once the address and the name are filled.
        const bool ready = !service.GetAddress().empty() && !service.GetSlotName().empty();
        ButtonOptions connect = ButtonOptions().Size(buttonSize).Color(ready ? THEME_COLOR : Colors::Gray);
        connect.disabled = !ready;
        connect.disabledTooltip = "Enter an address and a name first.";
        if (Button("Back##ApServerBack", ButtonOptions().Size(ImVec2(BackButtonWidth(), 0.0f)).Color(Colors::DarkGray))) {
            SetPreJoinStep(kStepOptions);
        }
        ImGui::SameLine();
        if (Button("Connect##ApConnect", connect)) {
            service.Connect();
        }
    }
    EndActionLine();
}

} // namespace Archipelia
