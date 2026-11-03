#include "LobbyDiscoveryPanel.h"

#include <string>
#include <vector>

#include "soh/Network/Archipelia/Lobby/LobbyDiscovery.h"
#include "soh/SohGui/SohGui.hpp"
#include "soh/SohGui/UIWidgets.hpp"

namespace Archipelia {

using namespace UIWidgets;
using Lobby::DiscoveredServer;
using Lobby::LobbyDiscovery;

namespace {

const ImVec4 kYellow(0.95f, 0.85f, 0.30f, 1.0f);
const ImVec4 kRed(0.95f, 0.30f, 0.30f, 1.0f);

bool sScanned = false; // a scan was started this session: an empty list then means nothing was heard

std::string RowText(const DiscoveredServer& server) {
    std::string text = server.beacon.name + "  " + server.address + "  Archipelago " + server.beacon.ap;
    text += server.beacon.open ? "  (a lobby is open)" : "  (no open lobby)";
    return text;
}

} // namespace

bool DrawLobbyDiscovery(bool disabled, std::string* address) {
    LobbyDiscovery& discovery = LobbyDiscovery::Instance();
    const bool scanning = discovery.Running();

    ButtonOptions find = ButtonOptions().Size(Sizes::Inline).Color(THEME_COLOR);
    find.disabled = disabled || scanning;
    find.disabledTooltip = scanning ? "Listening for servers..." : "You are already in a lobby.";
    find.tooltip = "Listens for a few seconds for Archipelia servers on this network. They advertise a name and an "
                   "address, not the lobby code: ask the host for the code.";
    if (Button("Find lobbies on this network##ApLobbyFind", find)) {
        discovery.Start();
        sScanned = true;
    }
    if (scanning) {
        ImGui::SameLine();
        ImGui::TextColored(kYellow, "Listening...");
    }

    const std::string error = discovery.Error();
    if (!error.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(kRed, "%s", error.c_str());
        ImGui::PopTextWrapPos();
        return false;
    }

    bool picked = false;
    const std::vector<DiscoveredServer> servers = discovery.Servers();
    if (servers.empty() && sScanned && !scanning) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("No Archipelia server answered on this network. Check that the host's server runs and is "
                            "on the same network, or type its address.");
        ImGui::PopTextWrapPos();
    }
    int index = 0;
    for (const DiscoveredServer& server : servers) {
        ImGui::PushID(index++);
        ButtonOptions use = ButtonOptions().Size(Sizes::Inline).Color(THEME_COLOR);
        use.disabled = disabled || !server.compatible;
        use.disabledTooltip = disabled ? "You are already in a lobby."
                                       : "This server needs a newer lobby protocol than this client speaks.";
        if (Button("Use##ApLobbyUse", use)) {
            *address = server.address;
            picked = true;
        }
        ImGui::SameLine();
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(RowText(server).c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopID();
    }
    return picked;
}

} // namespace Archipelia
