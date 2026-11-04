#include "ArchipeliaMenu.h"

#include "soh/Network/Archipelia/ArchipeliaService.h"
#include "soh/Network/Archipelia/Gui/ApServerPanel.h"
#include "soh/Network/Archipelia/Gui/LobbyPanel.h"
#include "soh/Network/Archipelia/Gui/OptionsPanel.h"
#include "soh/SohGui/SohMenu.h"
#include "soh/cvar_prefixes.h"

namespace Archipelia {

static const std::map<int32_t, const char*> sModeLabels = {
    { static_cast<int32_t>(ConnectionMode::Lobby), "Archipelia lobby" },
    { static_cast<int32_t>(ConnectionMode::Server), "Archipelago server" },
};

// Backing value for the combobox widget; synced from the service before every draw.
static int32_t sModeIndex = static_cast<int32_t>(ConnectionMode::Lobby);

void AddArchipeliaMenu(SohGui::SohMenu& menu) {
    menu.AddMenuEntry("Archipelia", CVAR_SETTING("Menu.ArchipeliaSidebarSection"));
    WidgetPath path = { "Archipelia", "Archipelia", SECTION_COLUMN_1 };
    menu.AddSidebarEntry("Archipelia", path.sidebarName, 1);

    menu.AddWidget(path, "Archipelia", WIDGET_SEPARATOR_TEXT);
    menu.AddWidget(path, "Connection Mode", WIDGET_COMBOBOX)
        .ValuePointer(&sModeIndex)
        .PreFunc([](WidgetInfo& info) {
            sModeIndex = static_cast<int32_t>(ArchipeliaService::GetInstance().GetMode());
        })
        .Callback([](WidgetInfo& info) {
            ArchipeliaService::GetInstance().SetMode(static_cast<ConnectionMode>(sModeIndex));
        })
        .Options(UIWidgets::ComboboxOptions().ComboMap(sModeLabels));

    // Server mode: the Archipelago connection panel. Lobby mode: join an Archipelia lobby.
    menu.AddWidget(path, "Connection", WIDGET_CUSTOM)
        .CustomFunction([](WidgetInfo& info) {
            if (ArchipeliaService::GetInstance().GetMode() == ConnectionMode::Server) {
                DrawServerPanel();
            } else {
                DrawLobbyPanel();
            }
        })
        .HideInSearch(true);

    // Options: the Archipelago-only rows and the YAML tools (the game options live in the Randomizer tab).
    WidgetPath optionsPath = { "Archipelia", "Options", SECTION_COLUMN_1 };
    menu.AddSidebarEntry("Archipelia", optionsPath.sidebarName, 1);
    menu.AddWidget(optionsPath, "Options", WIDGET_CUSTOM)
        .CustomFunction([](WidgetInfo& info) { DrawArchipelagoOptions(); })
        .HideInSearch(true);
}

} // namespace Archipelia
