#include "ApHintWindow.h"

#include <ship/Context.h>
#include <ship/window/Window.h>
#include <ship/window/gui/Gui.h>

#include "soh/Network/Archipelia/Archipelago/ApClient.h"
#include "soh/Network/Archipelia/Options/ApCVars.h"
#include "soh/ShipInit.hpp"

namespace Archipelia {

namespace {
struct StatusEntry {
    ApHintStatus status;
    const char* label;
    ImVec4 color;
};

// Statuses the receiving player may pick. Found is set by the server only.
const StatusEntry kPickable[] = {
    { ApHintStatus::Unspecified, "Unspecified", ImVec4(0.75f, 0.75f, 0.75f, 1.0f) },
    { ApHintStatus::NoPriority, "No priority", ImVec4(0.45f, 0.65f, 1.00f, 1.0f) },
    { ApHintStatus::Avoid, "Avoid", ImVec4(0.95f, 0.40f, 0.40f, 1.0f) },
    { ApHintStatus::Priority, "Priority", ImVec4(0.95f, 0.85f, 0.30f, 1.0f) },
};
const StatusEntry kFound = { ApHintStatus::Found, "Found", ImVec4(0.35f, 0.90f, 0.40f, 1.0f) };

const StatusEntry& EntryOf(ApHintStatus status) {
    if (status == ApHintStatus::Found) {
        return kFound;
    }
    for (const StatusEntry& entry : kPickable) {
        if (entry.status == status) {
            return entry;
        }
    }
    return kPickable[0];
}

std::string PlayerName(const ApClient& client, int slot, const std::string& name) {
    return name.empty() ? client.GetPlayerAlias(slot) : name;
}
} // namespace

void ApHintWindow::DrawElement() {
    ApClient& client = ApClient::GetInstance();

    ImGui::Checkbox("Show found##ApHintShowFound", &mShowFound);
    ImGui::SameLine();
    ImGui::Checkbox("Only items for me##ApHintOnlyMine", &mOnlyMine);
    ImGui::SameLine();
    ImGui::TextDisabled("Hint points: %d (a hint costs %d)", client.GetHintPoints(), client.GetHintCostPoints());

    if (!client.IsSlotConnected() && client.GetHints().empty()) {
        ImGui::TextDisabled("Not connected.");
        return;
    }

    const ImGuiTableFlags flags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable |
                                  ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;
    if (!ImGui::BeginTable("##ApHintTable", 5, flags)) {
        return;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Item", ImGuiTableColumnFlags_None, 1.4f);
    ImGui::TableSetupColumn("For", ImGuiTableColumnFlags_None, 1.0f);
    ImGui::TableSetupColumn("Location (found by)", ImGuiTableColumnFlags_None, 2.0f);
    ImGui::TableSetupColumn("Entrance", ImGuiTableColumnFlags_None, 1.0f);
    ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, 130.0f);
    ImGui::TableHeadersRow();

    bool any = false;
    int row = 0;
    for (const ApHint& hint : client.GetHints()) {
        if ((hint.found && !mShowFound) || (mOnlyMine && !hint.weReceive)) {
            continue;
        }
        any = true;
        ImGui::PushID(row++);
        ImGui::TableNextRow();

        ImGui::TableNextColumn();
        const ImVec4 itemColor = (hint.itemFlags & AP_FLAG_PROGRESSION) ? ImVec4(0.55f, 0.50f, 0.95f, 1.0f)
                                 : (hint.itemFlags & AP_FLAG_TRAP)      ? ImVec4(0.98f, 0.50f, 0.45f, 1.0f)
                                 : (hint.itemFlags & AP_FLAG_USEFUL)    ? ImVec4(0.40f, 0.55f, 1.00f, 1.0f)
                                                                        : ImVec4(0.35f, 0.90f, 0.95f, 1.0f);
        ImGui::TextColored(itemColor, "%s", hint.itemName.c_str());

        ImGui::TableNextColumn();
        ImGui::TextUnformatted(PlayerName(client, hint.receivingPlayer, hint.receivingName).c_str());

        ImGui::TableNextColumn();
        ImGui::Text("%s (%s)", hint.locationName.c_str(),
                    PlayerName(client, hint.findingPlayer, hint.findingName).c_str());

        ImGui::TableNextColumn();
        ImGui::TextUnformatted(hint.entrance.empty() ? "-" : hint.entrance.c_str());

        ImGui::TableNextColumn();
        const StatusEntry& current = EntryOf(hint.found ? ApHintStatus::Found : hint.status);
        if (hint.found || !hint.weReceive) {
            // Only the receiving player may change a hint, and a found hint is final
            ImGui::TextColored(current.color, "%s", current.label);
        } else {
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::PushStyleColor(ImGuiCol_Text, current.color);
            const bool open = ImGui::BeginCombo("##ApHintStatus", current.label);
            ImGui::PopStyleColor();
            if (open) {
                for (const StatusEntry& entry : kPickable) {
                    if (ImGui::Selectable(entry.label, entry.status == hint.status) &&
                        entry.status != hint.status) {
                        client.UpdateHint(hint.findingPlayer, hint.locationId, entry.status);
                    }
                }
                ImGui::EndCombo();
            }
        }
        ImGui::PopID();
    }
    if (!any) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextDisabled("No hints to show.");
    }
    ImGui::EndTable();
}

static std::shared_ptr<ApHintWindow> sWindow;

std::shared_ptr<Ship::GuiWindow> GetApHintWindow() {
    return sWindow;
}

static void RegisterApHintWindow() {
    if (sWindow != nullptr) {
        return;
    }
    sWindow = std::make_shared<ApHintWindow>(CVAR_AP_WINDOW_HINTS, "Archipelia Hints", ImVec2(760, 360));
    Ship::Context::GetRawInstance()->GetWindow()->GetGui()->AddGuiWindow(sWindow);
}

static RegisterShipInitFunc sRegisterApHintWindow(RegisterApHintWindow);

} // namespace Archipelia
