#include "ArchipeliaMenu.h"

#include <imgui.h>

#include "soh/Network/Archipelia/ArchipeliaService.h"
#include "soh/Network/Archipelia/Gui/ApServerPanel.h"
#include "soh/Network/Archipelia/Gui/LobbyConnectPanel.h"
#include "soh/Network/Archipelia/Gui/LobbyPanel.h"
#include "soh/Network/Archipelia/Gui/OptionsPanel.h"
#include "soh/Network/Archipelia/Gui/PageLayout.h"
#include "soh/SohGui/SohMenu.h"
#include "soh/SohGui/UIWidgets.hpp"
#include "soh/cvar_prefixes.h"

namespace Archipelia {

namespace {

// Height of the two panels of the first row, in font sizes: tall enough for the configuration rows, and for the lobby
// list or the session steps without scrolling for a few lobbies.
constexpr float kPanelEm = 21.0f;

// Connection type: Lobby | Server as two segments (switching it disconnects, ArchipeliaService::SetMode).
void DrawConnectionType() {
    ArchipeliaService& service = ArchipeliaService::GetInstance();
    const ConnectionMode mode = service.GetMode();
    static const char* const kTypes[] = { "Lobby", "Server" };
    BeginSpaceBetweenRow("Connection type", SegmentsWidth(kTypes, 2));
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
}

// Row 1, two columns: the configuration panel on the left; on the right the big container (the lobbies or the fields,
// then the session) with the status line and the action button under it, and the overlay window buttons once in a room.
// Row 2, full width: the collapsible Archipelago options (OptionsPanel.cpp).
void DrawPage() {
    const bool server = ArchipeliaService::GetInstance().GetMode() == ConnectionMode::Server;
    const float height = ImGui::GetFontSize() * kPanelEm;

    if (ImGui::BeginTable("##ApTopRow", 2, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (ImGui::BeginChild("##ApConfigPanel", ImVec2(0, height), ImGuiChildFlags_Borders)) {
            DrawConnectionType();
            ImGui::SeparatorText("Configuration");
            if (server) {
                DrawServerConfig();
            } else {
                DrawLobbyConfig();
            }
        }
        ImGui::EndChild();

        ImGui::TableNextColumn();
        if (ImGui::BeginChild("##ApContainer", ImVec2(0, height), ImGuiChildFlags_Borders)) {
            if (server) {
                DrawServerPane();
            } else {
                DrawLobbyPane();
            }
        }
        ImGui::EndChild();
        if (server) {
            DrawServerAction();
        } else {
            DrawLobbyAction();
        }
        if (server ? ServerInRoom() : LobbyInRoom()) {
            DrawWindowButtons();
        }
        ImGui::EndTable();
    }

    UIWidgets::Spacer(4.0f);
    DrawArchipelagoOptions();
}

} // namespace

// One page, one full-width column drawn by hand: two columns on the first row (configuration | container) and the
// Archipelago options on the second (the game options live in the Randomizer tab).
void AddArchipeliaMenu(SohGui::SohMenu& menu) {
    menu.AddMenuEntry("Archipelia", CVAR_SETTING("Menu.ArchipeliaSidebarSection"), true);
    menu.AddSidebarEntry("Archipelia", "Archipelia", 1);

    WidgetPath page = { "Archipelia", "Archipelia", SECTION_COLUMN_1 };
    menu.AddWidget(page, "Archipelia", WIDGET_CUSTOM).CustomFunction([](WidgetInfo& info) { DrawPage(); }).HideInSearch(true);
}

} // namespace Archipelia
