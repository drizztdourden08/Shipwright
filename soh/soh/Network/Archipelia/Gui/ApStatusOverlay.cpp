#include "ApStatusOverlay.h"

#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>
#include <ship/window/gui/Gui.h>
#include <ship/window/gui/IconsFontAwesome4.h>

#include "soh/Network/Archipelia/Archipelago/ApClient.h"
#include "soh/Network/Archipelia/Options/ApCVars.h"
#include "soh/ShipInit.hpp"
#include "soh/cvar_prefixes.h"

namespace Archipelia {

void ApStatusOverlay::Draw() {
    if (!IsVisible()) {
        return;
    }

    ImGui::PushStyleColor(ImGuiCol_WindowBg,
                          ImVec4(0, 0, 0, CVarGetFloat(CVAR_SETTING("Notifications.BgOpacity"), 0.5f)));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 4.0f);

    ImGui::SetNextWindowViewport(ImGui::GetMainViewport()->ID);
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetMainViewport()->Pos.x + 12.0f, ImGui::GetMainViewport()->Pos.y + 12.0f),
                            ImGuiCond_FirstUseEver);

    ImGui::Begin("Archipelia Status##ApStatusOverlay", nullptr,
                 ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing |
                     ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar |
                     ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoScrollbar);
    DrawElement();
    ImGui::End();

    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
}

void ApStatusOverlay::DrawElement() {
    const ApClient& client = ApClient::GetInstance();
    ImVec4 color;
    std::string text;
    switch (client.GetState()) {
        case ApState::Connecting:
            color = ImVec4(0.95f, 0.85f, 0.30f, 1.0f);
            text = "Connecting...";
            break;
        case ApState::SlotConnected:
            color = ImVec4(0.95f, 0.85f, 0.30f, 1.0f);
            text = "Connected, loading room data";
            break;
        case ApState::Ready:
            color = ImVec4(0.30f, 0.90f, 0.35f, 1.0f);
            text = "Connected as " + client.GetSnapshot().slotName;
            break;
        case ApState::Failed:
            color = ImVec4(0.95f, 0.30f, 0.30f, 1.0f);
            text = "Connection failed";
            break;
        case ApState::Disconnected:
        default:
            color = ImVec4(0.55f, 0.55f, 0.55f, 1.0f);
            text = "Not connected";
            break;
    }
    ImGui::TextColored(color, "%s", ICON_FA_CIRCLE);
    ImGui::SameLine();
    ImGui::Text("Archipelago: %s", text.c_str());
}

static std::shared_ptr<ApStatusOverlay> sWindow;

std::shared_ptr<Ship::GuiWindow> GetApStatusOverlay() {
    return sWindow;
}

static void RegisterApStatusOverlay() {
    if (sWindow != nullptr) {
        return;
    }
    sWindow = std::make_shared<ApStatusOverlay>(CVAR_AP_WINDOW_STATUS, "Archipelia Status");
    Ship::Context::GetRawInstance()->GetWindow()->GetGui()->AddGuiWindow(sWindow);
}

static RegisterShipInitFunc sRegisterApStatusOverlay(RegisterApStatusOverlay);

} // namespace Archipelia
