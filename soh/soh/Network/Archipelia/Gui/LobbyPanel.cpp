#include "LobbyPanel.h"

#include <string>
#include <vector>

#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>
#include <ship/window/gui/Gui.h>

#include "soh/Network/Archipelia/Archipelago/ApClient.h"
#include "soh/Network/Archipelia/ArchipeliaService.h"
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

// ---- Progress log ---------------------------------------------------------------------------------------------

enum class Mark { Ok, Wait, Fail };

struct LogLine {
    Mark mark;
    std::string text;
};

// Builds the log from what the lobby view shows, one line per step reached. Nothing secret goes in.
struct ProgressLog {
    std::vector<LogLine> lines;
    bool tracking = false;
    LobbyPhase phase = LobbyPhase::Idle;
    int finished = -1;
    std::string problem;
    bool failed = false;

    void Clear() {
        lines.clear();
        tracking = false;
        phase = LobbyPhase::Idle;
        finished = -1;
        problem.clear();
        failed = false;
    }

    // A new line closes the one still waiting.
    void Add(Mark mark, const std::string& text) {
        if (!lines.empty() && lines.back().mark == Mark::Wait) {
            lines.back().mark = Mark::Ok;
        }
        lines.push_back({ mark, text });
    }

    void SetLast(const std::string& text) {
        if (!lines.empty()) {
            lines.back().text = text;
        }
    }

    void Observe(const LobbyView& view) {
        if (view.phase == LobbyPhase::Idle && !tracking) {
            return;
        }
        tracking = true;
        if (view.phase == LobbyPhase::Uploading && view.uploadsFinished != finished) {
            finished = view.uploadsFinished;
            SetLastUploading(view);
        }
        if (view.problem && view.problem->message != problem) {
            problem = view.problem->message;
            Add(Mark::Fail, "Note: " + problem);
        }
        if (view.phase == phase) {
            return;
        }
        phase = view.phase;
        switch (phase) {
            case LobbyPhase::Info:
                Add(Mark::Wait, "Asking the lobby about itself (lobby.info)");
                break;
            case LobbyPhase::Hello:
                if (!view.lobbyAp.empty()) {
                    Add(Mark::Ok, "lobby.info: joinable, runs Archipelago " + view.lobbyAp);
                }
                Add(Mark::Wait, "Joining the lobby");
                break;
            case LobbyPhase::Uploading:
                Add(Mark::Ok, view.trust == Trust::Verified ? "World verified (signed apworld)"
                                                            : "Joined as an unlisted client (apworld not signed)");
                finished = view.uploadsFinished;
                Add(Mark::Wait, std::string());
                SetLastUploading(view);
                break;
            case LobbyPhase::Pending:
                Done("Uploaded the world and the YAML");
                Add(Mark::Wait, "Waiting for host approval");
                break;
            case LobbyPhase::Ready:
                Done("Approved by the host");
                Add(Mark::Wait, "Ready, waiting for the host to start the room");
                break;
            case LobbyPhase::Started:
                Done("Room started" + (view.roomAddress.empty() ? std::string() : " at " + view.roomAddress));
                break;
            case LobbyPhase::Failed:
                failed = true;
                Add(Mark::Fail, view.failure ? view.failure->message : "The join failed.");
                break;
            case LobbyPhase::Idle:
                break;
        }
    }

  private:
    void SetLastUploading(const LobbyView& view) {
        if (!lines.empty() && lines.back().mark == Mark::Wait) {
            SetLast("Uploading the world and the YAML (" + std::to_string(view.uploadsFinished) + "/" +
                    std::to_string(view.uploadsTotal) + ")");
        }
    }

    // Renames the line that was waiting and closes it, or adds a finished line.
    void Done(const std::string& text) {
        if (!lines.empty() && lines.back().mark == Mark::Wait) {
            lines.back().text = text;
            lines.back().mark = Mark::Ok;
        } else {
            Add(Mark::Ok, text);
        }
    }
};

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
            ImGui::TextColored(kYellow, "Lobby pending%s: waiting for host approval", name.c_str());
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

void DrawLog() {
    ImGui::TextUnformatted("Progress");
    if (ImGui::BeginChild("##ApLobbyLog", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 8.0f), true)) {
        if (sLog.lines.empty()) {
            ImGui::TextDisabled("Nothing yet. Press Join lobby.");
        }
        for (const LogLine& line : sLog.lines) {
            const bool ok = line.mark == Mark::Ok;
            ImGui::TextColored(ok ? kGreen : (line.mark == Mark::Wait ? kYellow : kRed), "%s",
                               ok ? "ok" : (line.mark == Mark::Wait ? ".." : "!!"));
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
        sLog.Add(Mark::Fail, "The player YAML is not valid. Fix it on the Options page.");
        return;
    }
    if (LobbyMode::HasSavedSeat(address, code)) {
        sLog.Add(Mark::Ok, "Resuming your saved seat in this lobby");
    }
    if (!LobbyMode::Start(address, code, options.SlotName(), yaml.text, display)) {
        sLog.Add(Mark::Fail, LobbyMode::LastError());
        return;
    }
    sStarting = true;
    sLog.tracking = true;
    sLog.Add(Mark::Wait, "Connecting to the lobby");
}

} // namespace

void DrawLobbyPanel() {
    OptionsState& options = OptionsState::Instance();
    options.EnsureLoaded();
    const LobbyView view = LobbyMode::State();
    sLog.Observe(view);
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
    DrawStatusHeader(view);
    const std::string error = LobbyMode::LastError();
    if (!error.empty() && view.phase != LobbyPhase::Failed) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(kRed, "%s", error.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::Separator();

    DrawField("Server", "##ApLobbyAddress", sAddress, CVAR_LOBBY_ADDRESS, active, "host:38290 (port is optional)");
    DrawField("Lobby code", "##ApLobbyCode", sCode, CVAR_LOBBY_CODE, active, "K7QM-4XT2");
    DrawField("Display name", "##ApLobbyDisplay", sDisplay, CVAR_LOBBY_DISPLAY_NAME, active,
              "Shown to the other members (empty = slot name)");
    DrawField("Slot name", "##ApLobbySlot", sSlot, CVAR_ARCHIPELIA_SLOT_NAME, active,
              "Your slot in the multiworld (shared with the Options page)");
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
    if (Button("Leave lobby##ApLobbyLeave", leave)) {
        LobbyMode::Leave();
        sStarting = false;
        sLog.Clear();
    }
    ImGui::SameLine();
    if (Button("Edit options##ApLobbyEditOptions", ButtonOptions().Size(Sizes::Inline).Color(THEME_COLOR))) {
        CVarSetString(CVAR_SETTING("Menu.ArchipeliaSidebarSection"), "Options");
    }

    if (view.phase == LobbyPhase::Started) {
        Spacer(4.0f);
        DrawRoomConnection();
    }
    Spacer(4.0f);
    DrawLog();
    ImGui::TextDisabled("Safe to close SoH. Joining again resumes this seat.");
}

} // namespace Archipelia
