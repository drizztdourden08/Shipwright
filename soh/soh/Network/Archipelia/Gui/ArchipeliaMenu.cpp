#include "ArchipeliaMenu.h"

#include <imgui.h>

#include "soh/Network/Archipelia/ArchipeliaService.h"
#include "soh/Network/Archipelia/Gui/ApServerPanel.h"
#include "soh/Network/Archipelia/Gui/LobbyConnectPanel.h"
#include "soh/Network/Archipelia/Gui/LobbyPanel.h"
#include "soh/Network/Archipelia/Gui/OptionsPanel.h"
#include "soh/SohGui/SohMenu.h"
#include "soh/cvar_prefixes.h"

namespace Archipelia {

// Lobby | Server as two segments (switching the mode disconnects, ArchipeliaService::SetMode).
static void DrawModeSwitch() {
    ArchipeliaService& service = ArchipeliaService::GetInstance();
    const ConnectionMode mode = service.GetMode();
    if (SegmentButton("Lobby##ApModeLobby", mode == ConnectionMode::Lobby, false, "")) {
        service.SetMode(ConnectionMode::Lobby);
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Join an Archipelia lobby.");
    }
    ImGui::SameLine();
    if (SegmentButton("Server##ApModeServer", mode == ConnectionMode::Server, false, "")) {
        service.SetMode(ConnectionMode::Server);
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Connect to a plain Archipelago server.");
    }
    ImGui::Spacing();
}

// One page, three columns, top-down: Connect (mode, fields, the action), Session (status and progress, the seed,
// the overlay windows) and the Archipelago options (the game options live in the Randomizer tab).
void AddArchipeliaMenu(SohGui::SohMenu& menu) {
    menu.AddMenuEntry("Archipelia", CVAR_SETTING("Menu.ArchipeliaSidebarSection"), true);
    menu.AddSidebarEntry("Archipelia", "Archipelia", 3);

    WidgetPath connect = { "Archipelia", "Archipelia", SECTION_COLUMN_1 };
    menu.AddWidget(connect, "Connect", WIDGET_SEPARATOR_TEXT);
    menu.AddWidget(connect, "Connection Mode", WIDGET_CUSTOM)
        .CustomFunction([](WidgetInfo& info) { DrawModeSwitch(); })
        .HideInSearch(true);
    // Server mode: the Archipelago connection fields. Lobby mode: join an Archipelia lobby.
    menu.AddWidget(connect, "Connection", WIDGET_CUSTOM)
        .CustomFunction([](WidgetInfo& info) {
            if (ArchipeliaService::GetInstance().GetMode() == ConnectionMode::Server) {
                DrawServerConnect();
            } else {
                DrawLobbyJoin();
            }
        })
        .HideInSearch(true);

    WidgetPath session = { "Archipelia", "Archipelia", SECTION_COLUMN_2 };
    menu.AddWidget(session, "Session", WIDGET_SEPARATOR_TEXT);
    menu.AddWidget(session, "Session Status", WIDGET_CUSTOM)
        .CustomFunction([](WidgetInfo& info) {
            if (ArchipeliaService::GetInstance().GetMode() == ConnectionMode::Server) {
                DrawServerSession();
            } else {
                DrawLobbySession();
            }
        })
        .HideInSearch(true);

    // The Archipelago-only rows and the YAML tools (the game options live in the Randomizer tab).
    WidgetPath options = { "Archipelia", "Archipelia", SECTION_COLUMN_3 };
    menu.AddWidget(options, "Archipelago options", WIDGET_SEPARATOR_TEXT);
    menu.AddWidget(options, "Options", WIDGET_CUSTOM)
        .CustomFunction([](WidgetInfo& info) { DrawArchipelagoOptions(); })
        .HideInSearch(true);
}

} // namespace Archipelia
