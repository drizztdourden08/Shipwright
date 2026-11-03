#include "LobbySummary.h"

#include <map>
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

// "3 players: Ship of Harkinian x2, Hollow Knight" from the room's player list.
std::string PlayersText(const ApSnapshot& snapshot) {
    std::map<std::string, int> games;
    for (const ApPlayer& player : snapshot.players) {
        games[player.game.empty() ? "unknown game" : player.game]++;
    }
    std::string text = std::to_string(snapshot.players.size()) + (snapshot.players.size() == 1 ? " player" : " players");
    std::string list;
    for (const auto& [game, count] : games) {
        list += (list.empty() ? "" : ", ") + game + (count > 1 ? " x" + std::to_string(count) : std::string());
    }
    return list.empty() ? text : text + ": " + list;
}

} // namespace

void DrawSessionValues(const std::string& server, const std::string& code, const std::string& displayName,
                       const std::string& slotName) {
    DrawRows("##ApSessionValues", { { "Server", server },
                                    { "Lobby code", code },
                                    { "Display name", displayName.empty() ? "same as the slot name" : displayName,
                                      displayName.empty() },
                                    { "Slot name", slotName } });
}

void DrawRoomSummary(const Lobby::LobbyView& view) {
    const ApClient& client = ApClient::GetInstance();
    const bool ready = client.IsSnapshotReady();
    const std::string waiting = "waiting for room data";
    std::vector<Row> rows;
    rows.push_back({ "Room address", view.roomAddress.empty() ? "not known yet" : view.roomAddress,
                     view.roomAddress.empty() });
    rows.push_back({ "Seed", ready && !client.GetSnapshot().roomSeed.empty() ? client.GetSnapshot().roomSeed : waiting,
                     !ready || client.GetSnapshot().roomSeed.empty() });
    if (ready) {
        const ApSnapshot& snapshot = client.GetSnapshot();
        rows.push_back({ "Slot", snapshot.slotName + " (team " + std::to_string(client.GetTeam()) + ", slot " +
                                     std::to_string(client.GetSlot()) + ")" });
        rows.push_back({ "Players", PlayersText(snapshot) });
    } else {
        rows.push_back({ "Slot", waiting, true });
        rows.push_back({ "Players", waiting, true });
    }
    ImGui::SeparatorText("Room");
    DrawRows("##ApRoomSummary", rows);
}

} // namespace Archipelia
