#include "LobbyPanel.h"

#include <algorithm>
#include <string>
#include <vector>

#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>
#include <ship/window/gui/Gui.h>

#include "soh/Network/Archipelia/Archipelago/ApClient.h"
#include "soh/Network/Archipelia/ArchipeliaService.h"
#include "soh/Network/Archipelia/Gui/ApServerPanel.h"
#include "soh/Network/Archipelia/Gui/LobbyDiscoveryPanel.h"
#include "soh/Network/Archipelia/Gui/LobbyProgressLog.h"
#include "soh/Network/Archipelia/Gui/LobbySummary.h"
#include "soh/Network/Archipelia/Gui/OptionsState.h"
#include "soh/Network/Archipelia/Lobby/LobbyCVars.h"
#include "soh/Network/Archipelia/Lobby/LobbyMessages.h"
#include "soh/Network/Archipelia/Lobby/LobbyMode.h"
#include "soh/Network/Archipelia/Options/OptionsCVars.h"
#include "soh/SohGui/SohGui.hpp"
#include "soh/SohGui/UIWidgets.hpp"

namespace Archipelia {

using namespace UIWidgets;
using Lobby::LobbyPhase;
using Lobby::LobbyView;
using Lobby::Trust;
namespace LobbyMode = Lobby::LobbyMode;

namespace {

const ImVec4 kGreen(0.30f, 0.90f, 0.35f, 1.0f);
const ImVec4 kYellow(0.95f, 0.85f, 0.30f, 1.0f);
const ImVec4 kRed(0.95f, 0.30f, 0.30f, 1.0f);

// A text box that follows its CVar-backed value unless it is being typed in (same idea as the Server panel).
struct FieldState {
    std::string text;
    std::string synced;
};

void Follow(FieldState& field, const char* cvar, const char* fallback = "") {
    const char* stored = CVarGetString(cvar, fallback);
    const std::string value = stored == nullptr ? std::string() : stored;
    if (field.synced != value && !ImGui::IsAnyItemActive()) {
        field.text = value;
        field.synced = value;
    }
}

// "label above, box below". Stores the text in `cvar` when it changed.
void DrawField(const char* label, const char* id, FieldState& field, const char* cvar, bool disabled,
               const char* hint) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    InputOptions options = InputOptions().Color(THEME_COLOR).Size(ImVec2(ImGui::GetFontSize() * 20.0f, 0));
    options.disabled = disabled;
    options.placeholder = hint;
    if (InputString(id, &field.text, options)) {
        field.synced = field.text;
        CVarSetString(cvar, field.text.c_str());
        Ship::Context::GetRawInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
    }
}

// ---- Progress log (LobbyProgressLog.h) --------------------------------------------------------------------------

ProgressLog sLog;
bool sStarting = false; // Join was accepted but the connection has not opened yet (the phase is still Idle)

// ---- Pieces of the page -----------------------------------------------------------------------------------------

// 0 = nothing reached yet, 1..5 = the strip steps. Options, Join, Host approval, Ready, Room.
int StepOf(LobbyPhase phase) {
    switch (phase) {
        case LobbyPhase::Info:
        case LobbyPhase::Hello:
        case LobbyPhase::Uploading:
            return 2;
        case LobbyPhase::Pending:
            return 3;
        case LobbyPhase::Ready:
            return 4;
        case LobbyPhase::Started:
            return 5;
        default:
            return 1;
    }
}

bool IsActive(LobbyPhase phase) {
    return phase != LobbyPhase::Idle && phase != LobbyPhase::Failed;
}

void DrawSteps(const LobbyView& view) {
    static const char* const kLabels[] = { "1 Options", "2 Join", "3 Host approval", "4 Ready", "5 Room" };
    static int sLastStep = 1; // where a failed join stopped
    if (view.phase != LobbyPhase::Failed) {
        sLastStep = StepOf(view.phase);
    }
    const int current = sLastStep;
    for (int i = 1; i <= 5; i++) {
        if (i > 1) {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", "\xC2\xB7"); // middle dot
            ImGui::SameLine();
        }
        if (i == current) {
            const ImVec4 color = view.phase == LobbyPhase::Failed ? kRed : kYellow;
            ImGui::TextColored(view.phase == LobbyPhase::Started ? kGreen : color, "[%s]", kLabels[i - 1]);
        } else if (i < current) {
            ImGui::TextUnformatted(kLabels[i - 1]);
        } else {
            ImGui::TextDisabled("%s", kLabels[i - 1]);
        }
    }
}

void DrawStatusHeader(const LobbyView& view) {
    const std::string name = view.lobbyName.empty() ? std::string() : " (" + view.lobbyName + ")";
    switch (view.phase) {
        case LobbyPhase::Idle:
            if (sStarting) {
                ImGui::TextColored(kYellow, "Connecting to the lobby...");
            } else {
                ImGui::TextDisabled("Not in a lobby");
            }
            break;
        case LobbyPhase::Info:
        case LobbyPhase::Hello:
            ImGui::TextColored(kYellow, "Joining the lobby%s...", name.c_str());
            break;
        case LobbyPhase::Uploading:
            ImGui::TextColored(kYellow, "Uploading to the lobby%s (%d/%d)", name.c_str(), view.uploadsFinished,
                               view.uploadsTotal);
            break;
        case LobbyPhase::Pending:
            if (view.admission != Lobby::Admission::Approved) {
                ImGui::TextColored(kYellow, "Lobby pending%s: waiting for host approval", name.c_str());
            } else {
                ImGui::TextColored(kYellow, "Lobby pending%s: %s", name.c_str(),
                                   view.slotWait.empty() ? "waiting for the host to accept the world" : view.slotWait.c_str());
            }
            break;
        case LobbyPhase::Ready:
            ImGui::TextColored(kGreen, "Lobby ready%s: waiting for the host to start the room", name.c_str());
            break;
        case LobbyPhase::Started:
            ImGui::TextColored(kGreen, "Room started%s", name.c_str());
            break;
        case LobbyPhase::Failed:
            ImGui::TextColored(kRed, "Could not join the lobby");
            break;
    }
    if (view.reconnecting) {
        ImGui::TextColored(kYellow, "Connection lost, reconnecting...");
    }
    if (!view.lobbyAp.empty() && view.phase != LobbyPhase::Failed) {
        ImGui::TextColored(kGreen, "Engine Archipelago %s matches the lobby", view.lobbyAp.c_str());
    }
    if (view.othersApproved >= 0 && IsActive(view.phase)) {
        ImGui::TextDisabled("Other members: %d approved, %d waiting", view.othersApproved,
                            view.othersPending < 0 ? 0 : view.othersPending);
    }
}

// The Archipelago client's side of a started room (what the Server panel shows).
void DrawRoomConnection() {
    const ApClient& client = ApClient::GetInstance();
    ImGui::AlignTextToFramePadding();
    switch (ArchipeliaService::GetInstance().GetStatus()) {
        case Status::Connected:
            if (client.IsSnapshotReady()) {
                ImGui::TextColored(kGreen, "Archipelago: connected as %s (team %d, slot %d)",
                                   client.GetSnapshot().slotName.c_str(), client.GetTeam(), client.GetSlot());
            } else {
                ImGui::TextColored(kYellow, "Archipelago: connected, loading room data...");
            }
            break;
        case Status::Failed: {
            ImGui::TextColored(kRed, "Archipelago: connection failed");
            const std::string error = ArchipeliaService::GetInstance().GetLastError();
            if (!error.empty()) {
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextColored(kRed, "%s", error.c_str());
                ImGui::PopTextWrapPos();
            }
            break;
        }
        default:
            ImGui::TextColored(kYellow, "Archipelago: connecting to the room...");
            break;
    }
}

// Sized to what is in it (3 to 10 lines), so a short log leaves no empty box behind.
void DrawLog() {
    ImGui::SeparatorText("Progress");
    if (sLog.lines.empty()) {
        ImGui::TextDisabled("Nothing yet. Press Join lobby.");
        return;
    }
    const float lines = std::clamp(static_cast<float>(sLog.lines.size()) + 0.6f, 3.0f, 10.0f);
    if (ImGui::BeginChild("##ApLobbyLog", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * lines), true)) {
        for (const LogLine& line : sLog.lines) {
            const bool ok = line.mark == LogMark::Ok;
            const bool yellow = line.mark == LogMark::Wait || line.mark == LogMark::Note;
            ImGui::TextColored(ok ? kGreen : (yellow ? kYellow : kRed), "%s",
                               ok ? "ok" : (line.mark == LogMark::Wait ? ".." : (line.mark == LogMark::Note ? "--" : "!!")));
            ImGui::SameLine();
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted(line.text.c_str());
            ImGui::PopTextWrapPos();
        }
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4.0f) {
            ImGui::SetScrollHereY(1.0f);
        }
    }
    ImGui::EndChild();
}

void Join(const std::string& address, const std::string& code, const std::string& display) {
    OptionsState& options = OptionsState::Instance();
    const PlayerYamlResult& yaml = options.Preview();
    sLog.Clear();
    if (!yaml.ok) {
        sLog.Add(LogMark::Fail, "The player YAML is not valid. Fix it on the Options page.");
        return;
    }
    if (LobbyMode::HasSavedSeat(address, code)) {
        sLog.Add(LogMark::Ok, "Resuming your saved seat in this lobby");
    }
    if (!LobbyMode::Start(address, code, options.SlotName(), yaml.text, display)) {
        sLog.Add(LogMark::Fail, LobbyMode::LastError());
        return;
    }
    sStarting = true;
    sLog.tracking = true;
    sLog.Add(LogMark::Wait, "Connecting to the lobby");
}

} // namespace

void DrawLobbyPanel() {
    OptionsState& options = OptionsState::Instance();
    options.EnsureLoaded();
    const LobbyView view = LobbyMode::State();
    sLog.Observe(view);
    for (const std::string& notice : LobbyMode::TakeNotices()) { // the saved seat was cleared, a fresh join started...
        sLog.AddNote(notice);
    }
    if (view.phase != LobbyPhase::Idle) {
        sStarting = false;
    }
    const bool active = IsActive(view.phase) || sStarting;

    static FieldState sAddress;
    static FieldState sCode;
    static FieldState sDisplay;
    static FieldState sSlot;
    Follow(sAddress, CVAR_LOBBY_ADDRESS);
    Follow(sCode, CVAR_LOBBY_CODE);
    Follow(sDisplay, CVAR_LOBBY_DISPLAY_NAME);
    Follow(sSlot, CVAR_ARCHIPELIA_SLOT_NAME, CVAR_ARCHIPELIA_SLOT_NAME_DEFAULT);

    DrawSteps(view);
    if (view.phase == LobbyPhase::Started) {
        DrawRoomSummary(view);
    }
    DrawStatusHeader(view);
    const std::string error = LobbyMode::LastError();
    if (!error.empty() && view.phase != LobbyPhase::Failed && view.phase != LobbyPhase::Started) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(kRed, "%s", error.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::Separator();

    if (active) {
        // The session runs with these values; they are shown, not edited.
        DrawSessionValues(sAddress.text, sCode.text, sDisplay.text, sSlot.text);
    } else {
        DrawField("Server", "##ApLobbyAddress", sAddress, CVAR_LOBBY_ADDRESS, false, "host:38290 (port is optional)");
        std::string found;
        if (DrawLobbyDiscovery(false, &found)) { // "Use" on a server heard on the network: fills the Server field
            sAddress.text = found;
            sAddress.synced = found;
            CVarSetString(CVAR_LOBBY_ADDRESS, found.c_str());
            Ship::Context::GetRawInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
        }
        DrawField("Lobby code", "##ApLobbyCode", sCode, CVAR_LOBBY_CODE, false, "K7QM-4XT2");
        DrawField("Display name", "##ApLobbyDisplay", sDisplay, CVAR_LOBBY_DISPLAY_NAME, false,
                  "Shown to the other members (empty = slot name)");
        DrawField("Slot name", "##ApLobbySlot", sSlot, CVAR_ARCHIPELIA_SLOT_NAME, false,
                  "Your slot in the multiworld (shared with the Options page)");
    }
    Spacer(4.0f);

    const PlayerYamlResult& yaml = options.Preview();
    if (!yaml.ok && !active) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(kYellow, "The player YAML from the Options page is not valid yet: %s",
                           yaml.issues.empty() ? "see the Options page." : yaml.issues.front().c_str());
        ImGui::PopTextWrapPos();
    }

    ButtonOptions join = ButtonOptions().Size(Sizes::Inline).Color(THEME_COLOR);
    join.disabled = active || sAddress.text.empty() || sCode.text.empty() || sSlot.text.empty() || !yaml.ok;
    join.disabledTooltip = active ? "You are already in a lobby." : "Enter a server, a lobby code and a valid slot.";
    if (Button("Join lobby##ApLobbyJoin", join)) {
        Join(sAddress.text, sCode.text, sDisplay.text);
    }
    ImGui::SameLine();
    ButtonOptions leave = ButtonOptions().Size(Sizes::Inline).Color(Colors::Red);
    const bool hasSeat = LobbyMode::HasSavedSeat(sAddress.text, sCode.text);
    leave.disabled = view.phase == LobbyPhase::Idle && !hasSeat && !sStarting;
    leave.disabledTooltip = "You are not in a lobby.";
    leave.tooltip = "Leaves the lobby. A room that already started keeps its Archipelago connection: use Disconnect "
                    "room to close that too.";
    if (Button("Leave lobby##ApLobbyLeave", leave)) {
        const bool keeping = LobbyMode::HasRoom();
        LobbyMode::Leave(true);
        sStarting = false;
        sLog.Clear();
        if (keeping) {
            sLog.Add(LogMark::Ok, "Left the lobby. The Archipelago connection to the room stays open.");
        }
    }
    if (LobbyMode::HasRoom()) {
        ImGui::SameLine();
        if (Button("Disconnect room##ApLobbyDisconnectRoom",
                   ButtonOptions().Size(Sizes::Inline).Color(Colors::Red))) {
            LobbyMode::DisconnectRoom();
            sLog.Add(LogMark::Ok, "Disconnected from the room.");
        }
    }
    ImGui::SameLine();
    if (Button("Edit options##ApLobbyEditOptions", ButtonOptions().Size(Sizes::Inline).Color(THEME_COLOR))) {
        CVarSetString(CVAR_SETTING("Menu.ArchipeliaSidebarSection"), "Options");
    }

    if (view.phase == LobbyPhase::Started || (view.phase == LobbyPhase::Idle && LobbyMode::HasRoom())) {
        Spacer(4.0f);
        DrawRoomConnection(); // after Leave lobby the room can still be connected
        DrawSeedBanner();
    }
    Spacer(4.0f);
    DrawLog();
    Spacer(2.0f);
    ImGui::TextDisabled("Safe to close SoH. Joining again resumes this seat.");
}

} // namespace Archipelia
