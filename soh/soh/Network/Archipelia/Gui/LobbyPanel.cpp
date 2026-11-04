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
#include "soh/Network/Archipelia/Gui/GuiText.h"
#include "soh/Network/Archipelia/Gui/ApServerPanel.h"
#include "soh/Network/Archipelia/Gui/LobbyConnectPanel.h"
#include "soh/Network/Archipelia/Gui/LobbyProgressLog.h"
#include "soh/Network/Archipelia/Gui/LobbySummary.h"
#include "soh/Network/Archipelia/Gui/OptionsState.h"
#include "soh/Network/Archipelia/Gui/PageLayout.h"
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
    // The strip wraps to a new line when the next step does not fit in the column.
    const float avail = ImGui::GetContentRegionAvail().x;
    const float dotWidth = ImGui::CalcTextSize("\xC2\xB7").x + ImGui::GetStyle().ItemSpacing.x * 2.0f;
    float used = 0.0f;
    for (int i = 1; i <= 5; i++) {
        const float width = ImGui::CalcTextSize(kLabels[i - 1]).x;
        if (i > 1 && used + dotWidth + width <= avail) {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", "\xC2\xB7"); // middle dot
            ImGui::SameLine();
            used += dotWidth + width;
        } else {
            used = width;
        }
        // Colour only: the current step in yellow (green once the room started, red when the join failed), the steps
        // before it in the ok colour, the ones after it dim.
        if (i == current) {
            const ImVec4 color = view.phase == LobbyPhase::Failed ? kRed : kYellow;
            ImGui::TextColored(view.phase == LobbyPhase::Started ? kGreen : color, "%s", kLabels[i - 1]);
        } else if (i < current) {
            ImGui::TextColored(kGreen, "%s", kLabels[i - 1]);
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
                WrappedColored(kYellow, "Connecting to the lobby...");
            } else {
                WrappedDisabled("Not in a lobby");
            }
            break;
        case LobbyPhase::Info:
        case LobbyPhase::Hello:
            WrappedColored(kYellow, "Joining the lobby%s...", name.c_str());
            break;
        case LobbyPhase::Uploading:
            WrappedColored(kYellow, "Uploading to the lobby%s (%d/%d)", name.c_str(), view.uploadsFinished,
                               view.uploadsTotal);
            break;
        case LobbyPhase::Pending:
            if (view.admission != Lobby::Admission::Approved) {
                WrappedColored(kYellow, "Lobby pending%s: waiting for host approval", name.c_str());
            } else {
                WrappedColored(kYellow, "Lobby pending%s: %s", name.c_str(),
                                   view.slotWait.empty() ? "waiting for the host to accept the world" : view.slotWait.c_str());
            }
            break;
        case LobbyPhase::Ready:
            WrappedColored(kGreen, "Lobby ready%s: waiting for the host to start the room", name.c_str());
            break;
        case LobbyPhase::Started:
            WrappedColored(kGreen, "Room started%s", name.c_str());
            break;
        case LobbyPhase::Failed:
            WrappedColored(kRed, "Could not join the lobby");
            break;
    }
    if (view.reconnecting) {
        WrappedColored(kYellow, "Connection lost, reconnecting...");
    }
    if (!view.lobbyAp.empty() && view.phase != LobbyPhase::Failed) {
        WrappedColored(kGreen, "Engine Archipelago %s matches the lobby", view.lobbyAp.c_str());
    }
    if (view.othersApproved >= 0 && IsActive(view.phase)) {
        WrappedDisabled("Other members: %d approved, %d waiting", view.othersApproved,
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
                WrappedColored(kGreen, "Archipelago: connected"); // who we are is in the Room block
            } else {
                WrappedColored(kYellow, "Archipelago: connected, loading room data...");
            }
            break;
        case Status::Failed: {
            WrappedColored(kRed, "Archipelago: connection failed");
            const std::string error = ArchipeliaService::GetInstance().GetLastError();
            if (!error.empty()) {
                ImGui::PushTextWrapPos(0.0f);
                WrappedColored(kRed, "%s", error.c_str());
                ImGui::PopTextWrapPos();
            }
            break;
        }
        default:
            WrappedColored(kYellow, "Archipelago: connecting to the room...");
            break;
    }
}

// Sized to what is in it (3 to 10 lines), so a short log leaves no empty box behind. Nothing before the first line.
void DrawLog() {
    if (sLog.lines.empty()) {
        return;
    }
    ImGui::SeparatorText("Progress");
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

void Join(const LobbyChoice& choice) {
    OptionsState& options = OptionsState::Instance();
    const PlayerYamlResult& yaml = options.Preview();
    sLog.Clear();
    if (!yaml.ok) {
        sLog.Add(LogMark::Fail, "The player YAML is not valid. Fix it in the Archipelago options.");
        return;
    }
    if (LobbyMode::HasSavedSeat(choice.address, choice.lobby)) {
        sLog.Add(LogMark::Ok, "Resuming your saved seat in this lobby");
    }
    LobbyMode::JoinRequest request;
    request.address = choice.address;
    request.lobby = choice.lobby;
    request.slot = options.SlotName();
    request.yaml = yaml.text;
    request.seat = choice.seat; // the display name is the slot name
    if (!LobbyMode::Start(request)) {
        sLog.Add(LogMark::Fail, LobbyMode::LastError());
        return;
    }
    sStarting = true;
    sLog.tracking = true;
    sLog.Add(LogMark::Wait, "Connecting to the lobby");
}

// The lobby state once per frame: the first part of the page that draws does it, the others reuse the result.
LobbyView sView;
bool sActive = false; // a lobby session runs (or a join was just accepted)
int sSyncedFrame = -1;

void Sync() {
    const int frame = ImGui::GetFrameCount();
    if (frame == sSyncedFrame) {
        return;
    }
    sSyncedFrame = frame;
    OptionsState::Instance().EnsureLoaded();
    sView = LobbyMode::State();
    sLog.Observe(sView);
    for (const std::string& notice : LobbyMode::TakeNotices()) { // the saved seat was cleared, a fresh join started...
        sLog.AddNote(notice);
    }
    if (sView.phase != LobbyPhase::Idle) {
        sStarting = false;
    }
    sActive = IsActive(sView.phase) || sStarting;
}

// The Archipelago connection to the host's room, with Disconnect room and the seed step. After Leave lobby the room
// can still be connected.
void DrawRoomBlock() {
    Spacer(4.0f);
    DrawRoomConnection();
    if (LobbyMode::HasRoom()) {
        if (Button("Disconnect room##ApLobbyDisconnectRoom", ButtonOptions().Size(Sizes::Inline).Color(Colors::Red))) {
            LobbyMode::DisconnectRoom();
            sLog.Add(LogMark::Ok, "Disconnected from the room.");
        }
    }
    DrawSeedBanner();
}

// What Join lobby does with the page's choice; set by DrawLobbyPane in every frame, read by DrawLobbyAction.
LobbyChoice sChoice;

} // namespace

void DrawLobbyConfig() {
    Sync();
    DrawLobbyConfigRows(sActive);
    DrawNameRow(sActive);
}

void DrawLobbyPane() {
    Sync();
    const LobbyView& view = sView;
    sChoice = DrawLobbyConnect(sActive, view);
    if (!sActive) {
        // The lobbies or the fields were drawn by DrawLobbyConnect; a saved seat can be forgotten here.
        if (LobbyMode::HasSavedSeat(sChoice.address, sChoice.lobby)) {
            WrappedDisabled("You have a saved seat in this lobby: Join lobby resumes it.");
            if (Button("Forget saved seat##ApLobbyForgetSeat", ButtonOptions().Size(Sizes::Inline).Color(Colors::Red))) {
                LobbyMode::Leave(true);
                sStarting = false;
                sLog.Clear();
            }
        }
        if (LobbyMode::HasRoom()) {
            ImGui::Separator();
            DrawRoomBlock(); // the room of a lobby that was left stays connected until Disconnect room
        }
        DrawLog(); // how the last join went
        return;
    }

    DrawSteps(view);
    DrawSessionValues(sChoice.address, sChoice.lobbyLabel, sChoice.name);
    if (view.phase == LobbyPhase::Started) {
        DrawRoomSummary(view);
    }
    if (view.phase == LobbyPhase::Started || LobbyMode::HasRoom()) {
        DrawRoomBlock();
    }
    DrawLog();
}

void DrawLobbyAction() {
    Sync();
    const LobbyView& view = sView;
    OptionsState& options = OptionsState::Instance();
    const PlayerYamlResult& yaml = options.Preview();
    const ImVec2 buttonSize(ActionButtonWidth(), 0.0f);

    if (!BeginActionLine("##ApLobbyAction")) {
        return;
    }
    DrawStatusHeader(view);
    const std::string error = LobbyMode::LastError();
    if (!error.empty() && view.phase != LobbyPhase::Failed && view.phase != LobbyPhase::Started) {
        WrappedColored(kRed, "%s", error.c_str());
    }
    if (!yaml.ok && !sActive) {
        WrappedColored(kYellow, "The player YAML is not valid yet: %s",
                       yaml.issues.empty() ? "see the Archipelago options." : yaml.issues.front().c_str());
    }

    NextActionCell();
    if (sActive) {
        ButtonOptions leave = ButtonOptions().Size(buttonSize).Color(Colors::Red);
        leave.tooltip = "Leaves the lobby. A room that already started keeps its Archipelago connection: use "
                        "Disconnect room to close that too.";
        if (Button("Leave lobby##ApLobbyLeave", leave)) {
            const bool keeping = LobbyMode::HasRoom();
            LobbyMode::Leave(true);
            sStarting = false;
            sLog.Clear();
            if (keeping) {
                sLog.Add(LogMark::Ok, "Left the lobby. The Archipelago connection to the room stays open.");
            }
        }
    } else {
        // Highlighted once a lobby is picked (Auto) or the fields are filled (Manual).
        const bool ready = sChoice.ready && yaml.ok;
        ButtonOptions join = ButtonOptions().Size(buttonSize).Color(ready ? THEME_COLOR : Colors::Gray);
        join.disabled = !ready;
        join.disabledTooltip = !sChoice.ready ? sChoice.missing : "Fix the player YAML in the Archipelago options.";
        join.tooltip = "Safe to close SoH after joining: joining again resumes this seat.";
        if (Button("Join lobby##ApLobbyJoin", join)) {
            Join(sChoice);
        }
    }
    EndActionLine();
}

bool LobbyInRoom() {
    Sync();
    return sView.phase == LobbyPhase::Started || LobbyMode::HasRoom();
}

} // namespace Archipelia
