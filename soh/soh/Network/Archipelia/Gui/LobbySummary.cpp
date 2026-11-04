#include "LobbySummary.h"

#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

#include "soh/Network/Archipelia/Archipelago/ApClient.h"
#include "soh/Network/Archipelia/Gui/GuiText.h"

namespace Archipelia {

namespace {

struct Row {
    const char* key;
    std::string value;
    bool dim = false; // a placeholder instead of a real value
};

void DrawRows(const char* id, const std::vector<Row>& rows) {
    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_PadOuterX;
    if (!ImGui::BeginTable(id, 2, flags)) {
        return;
    }
    ImGui::TableSetupColumn("##key", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 8.0f);
    ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch);
    for (const Row& row : rows) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", row.key);
        ImGui::TableNextColumn();
        if (row.dim) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        }
        EllipsisText(row.value);
        if (row.dim) {
            ImGui::PopStyleColor();
        }
    }
    ImGui::EndTable();
}

} // namespace

void DrawServerInformation(const ServerInfo& info) {
    const ApClient& client = ApClient::GetInstance();
    const bool ready = client.IsSnapshotReady();
    const std::string waiting = "waiting for room data";
    std::vector<Row> rows;
    rows.push_back({ "Server", info.server.empty() ? "not chosen" : info.server, info.server.empty() });
    if (info.lobbyMode) {
        rows.push_back({ "Lobby", info.lobby.empty() ? "not chosen" : info.lobby, info.lobby.empty() });
    }
    rows.push_back({ "Name", info.name });
    if (info.lobbyMode) {
        const std::string address =
            !info.roomAddress.empty() ? info.roomAddress : (ready ? client.GetSnapshot().uri : std::string());
        rows.push_back({ "Room address", address.empty() ? "not known yet" : address, address.empty() });
    }
    const bool hasSeed = ready && !client.GetSnapshot().roomSeed.empty();
    rows.push_back({ "Seed", hasSeed ? client.GetSnapshot().roomSeed : waiting, !hasSeed });
    if (ready) {
        const ApSnapshot& snapshot = client.GetSnapshot();
        rows.push_back({ "Slot", snapshot.slotName + " (team " + std::to_string(client.GetTeam()) + ", slot " +
                                     std::to_string(client.GetSlot()) + ")" });
    } else {
        rows.push_back({ "Slot", waiting, true });
    }
    ImGui::SeparatorText("Server information");
    DrawRows("##ApServerInfo", rows);
}

namespace {

const char* SlotStateText(const Lobby::OwnSlot& slot) {
    switch (slot.status) {
        case Lobby::SlotStatus::Uploading:
            return "uploading";
        case Lobby::SlotStatus::Checking:
            return "being checked";
        case Lobby::SlotStatus::WaitingConsent:
            return "waiting for the host to allow this world";
        case Lobby::SlotStatus::Ok:
            return "ok";
        case Lobby::SlotStatus::Refused:
            return "refused";
    }
    return "";
}

} // namespace

void DrawPlayerList(const Lobby::LobbyView* view) {
    const ApClient& client = ApClient::GetInstance();
    ImGui::SeparatorText("Players");
    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_PadOuterX;
    if (client.IsSnapshotReady()) {
        // In the room: every player and the game they play.
        if (!ImGui::BeginTable("##ApPlayers", 3, flags)) {
            return;
        }
        ImGui::TableSetupColumn("Player", ImGuiTableColumnFlags_WidthStretch, 3.0f);
        ImGui::TableSetupColumn("Game", ImGuiTableColumnFlags_WidthStretch, 3.0f);
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 4.0f);
        ImGui::TableHeadersRow();
        for (const ApPlayer& player : client.GetSnapshot().players) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            EllipsisText(player.alias.empty() ? player.name : player.alias);
            ImGui::TableNextColumn();
            EllipsisText(player.game.empty() ? "unknown game" : player.game);
            ImGui::TableNextColumn();
            if (player.slot == client.GetSlot()) {
                ImGui::TextDisabled("you");
            }
        }
        ImGui::EndTable();
        return;
    }
    if (view == nullptr || view->slots.empty()) {
        WrappedDisabled("No players yet.");
        return;
    }
    // In the lobby: our own slots with where they stand, and how many other members are approved.
    if (ImGui::BeginTable("##ApLobbyMembers", 3, flags)) {
        ImGui::TableSetupColumn("Player", ImGuiTableColumnFlags_WidthStretch, 3.0f);
        ImGui::TableSetupColumn("Game", ImGuiTableColumnFlags_WidthStretch, 3.0f);
        ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthStretch, 4.0f);
        ImGui::TableHeadersRow();
        for (const Lobby::OwnSlot& slot : view->slots) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            EllipsisText(slot.name + " (you)");
            ImGui::TableNextColumn();
            EllipsisText(slot.game.empty() ? "unknown game" : slot.game);
            ImGui::TableNextColumn();
            EllipsisText(view->admission != Lobby::Admission::Approved ? "waiting for host approval"
                                                                       : SlotStateText(slot));
        }
        ImGui::EndTable();
    }
    if (view->othersApproved >= 0) {
        WrappedDisabled("Other members: %d approved, %d waiting", view->othersApproved,
                        view->othersPending < 0 ? 0 : view->othersPending);
    }
}

} // namespace Archipelia
