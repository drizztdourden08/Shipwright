#include "ArchipeliaMenu.h"

#include <imgui.h>

#include "soh/Network/Archipelia/ArchipeliaService.h"
#include "soh/Network/Archipelia/Gui/ApServerPanel.h"
#include "soh/Network/Archipelia/Gui/LobbyPanel.h"
#include "soh/Network/Archipelia/Gui/OptionsPanel.h"
#include "soh/Network/Archipelia/Gui/PageLayout.h"
#include "soh/Network/Archipelia/Gui/PageSteps.h"
#include "soh/Network/Archipelia/Gui/SegmentedControl.h"
#include "soh/Network/Archipelia/Gui/Stepper.h"
#include "soh/Network/Archipelia/Lobby/LobbyMode.h"
#include "soh/SohGui/SohMenu.h"
#include "soh/SohGui/UIWidgets.hpp"
#include "soh/cvar_prefixes.h"

namespace Archipelia {

namespace {

// The steps of the two wizards (PageSteps.h numbers them from 1).
const char* const kLobbySteps[] = { "Options", "Join lobby", "Host approval", "Ready", "Playing" };
const char* const kServerSteps[] = { "Options", "Connect", "Playing" };

// The title above the container, by step.
const char* TitleOf(bool server, int step) {
    if (step == kStepOptions) {
        return "Archipelago options";
    }
    if (server) {
        return step == kStepJoin ? "Connect to a server" : "Playing";
    }
    static const char* const kTitles[] = { "", "", "Join a lobby", "Waiting for the host's approval",
                                           "Ready: waiting for the host to start the room", "Playing" };
    return kTitles[step];
}

// Connection type: Lobby | Server (switching it disconnects, ArchipeliaService::SetMode).
void DrawConnectionType() {
    ArchipeliaService& service = ArchipeliaService::GetInstance();
    static const char* const kTypes[] = { "Lobby", "Server" };
    static const char* const kTips[] = { "Join an Archipelia lobby.", "Connect to a plain Archipelago server." };
    SegmentedOptions options;
    options.tooltips = kTips;
    int selected = service.GetMode() == ConnectionMode::Server ? 1 : 0;
    BeginSpaceBetweenRow("Connection type", SegmentedControlWidth(kTypes, 2));
    if (SegmentedControl("##ApConnectionType", kTypes, 2, &selected, options)) {
        service.SetMode(selected == 1 ? ConnectionMode::Server : ConnectionMode::Lobby);
    }
}

// The step the page shows: the session's once a join started, else the one picked (or forced by the autotest).
struct PageState {
    bool server = false;
    bool inSession = false;
    int step = kStepOptions;
    bool failed = false; // the join stopped on its step
};

PageState ReadState() {
    ArchipeliaService& service = ArchipeliaService::GetInstance();
    PageState state;
    state.server = service.GetMode() == ConnectionMode::Server;
    const int session = state.server ? ServerSessionStep() : LobbySessionStep();
    state.inSession = session != 0;
    const int forced = ForcedPageStep();
    if (state.inSession) {
        state.step = forced == kStepOptions ? kStepOptions : session;
    } else {
        state.step = forced != 0 ? forced : PreJoinStep();
        state.failed = state.step == kStepJoin &&
                       (state.server ? service.GetStatus() == Status::Failed : LobbyJoinFailed());
    }
    return state;
}

// The page: the connection type alone on top, a full-width separator, then two columns. Left, the stepper (only as wide
// as its labels). Right, the title of the step, the bordered container with the step's content, and the action line
// (the whole status at the left, the one button at the right).
void DrawPage() {
    DrawConnectionType();
    ImGui::Separator();
    ImGui::Spacing();

    const PageState state = ReadState();
    const char* const* labels = state.server ? kServerSteps : kLobbySteps;
    const int count = state.server ? 3 : 5;

    if (!ImGui::BeginTable("##ApBody", 2, ImGuiTableFlags_None)) {
        return;
    }
    ImGui::TableSetupColumn("##steps", ImGuiTableColumnFlags_WidthFixed,
                            StepperWidth(labels, count) + ImGui::GetFontSize());
    ImGui::TableSetupColumn("##content", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableNextRow();

    ImGui::TableNextColumn();
    // Before a join Options and Join are clickable; from the join on the stepper only follows the session.
    const int clicked = DrawStepper("##ApStepper", labels, count, state.step - 1, state.inSession ? 0u : 0x3u,
                                    state.failed);
    if (clicked >= 0) {
        SetPreJoinStep(clicked + 1);
    }

    ImGui::TableNextColumn();
    ImGui::TextUnformatted(TitleOf(state.server, state.step));
    ImGui::Spacing();
    // The container grows with its content; the page scrolls, nothing is cut off.
    if (ImGui::BeginChild("##ApContainer", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY)) {
        if (state.step == kStepOptions) {
            DrawOptionsStep();
        } else if (state.server) {
            if (state.step == kStepJoin) {
                DrawServerJoinStep();
            } else {
                DrawServerSessionStep();
            }
        } else if (state.step == kStepJoin) {
            DrawLobbyJoinStep();
        } else {
            DrawLobbySessionStep(state.step == 5);
        }
    }
    ImGui::EndChild();
    ImGui::Spacing();
    if (state.server) {
        DrawServerAction(state.step);
    } else {
        DrawLobbyAction(state.step);
    }
    ImGui::EndTable();
}

} // namespace

bool PageInSession() {
    if (ArchipeliaService::GetInstance().GetMode() == ConnectionMode::Server) {
        const Status status = ArchipeliaService::GetInstance().GetStatus();
        return status == Status::Connecting || status == Status::Connected;
    }
    const Lobby::LobbyPhase phase = Lobby::LobbyMode::State().phase;
    return (phase != Lobby::LobbyPhase::Idle && phase != Lobby::LobbyPhase::Failed) || Lobby::LobbyMode::HasRoom();
}

// One page, one full-width column drawn by hand: the connection type on top, then the stepper and the step's container
// (the game options live in the Randomizer tab).
void AddArchipeliaMenu(SohGui::SohMenu& menu) {
    menu.AddMenuEntry("Archipelia", CVAR_SETTING("Menu.ArchipeliaSidebarSection"), true);
    menu.AddSidebarEntry("Archipelia", "Archipelia", 1);

    WidgetPath page = { "Archipelia", "Archipelia", SECTION_COLUMN_1 };
    menu.AddWidget(page, "Archipelia", WIDGET_CUSTOM).CustomFunction([](WidgetInfo& info) { DrawPage(); }).HideInSearch(true);
}

} // namespace Archipelia
