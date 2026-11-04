#include "LobbyConnectPanel.h"

#include <algorithm>
#include <cctype>
#include <optional>
#include <string>
#include <vector>

#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>
#include <ship/window/gui/Gui.h>

#include "soh/Network/Archipelia/Gui/GuiText.h"
#include "soh/Network/Archipelia/Gui/ErrorTexts.h"
#include "soh/Network/Archipelia/Gui/PageLayout.h"
#include "soh/Network/Archipelia/Lobby/LobbyBrowser.h"
#include "soh/Network/Archipelia/Lobby/LobbyCVars.h"
#include "soh/Network/Archipelia/Lobby/LobbyDiscovery.h"
#include "soh/Network/Archipelia/Lobby/LobbyMode.h"
#include "soh/Network/Archipelia/Options/OptionsCVars.h"
#include "soh/SohGui/SohGui.hpp"
#include "soh/SohGui/UIWidgets.hpp"

namespace Archipelia {

using namespace UIWidgets;
using Lobby::BrowsedLobby;
using Lobby::LobbyBrowser;
using Lobby::LobbyCheck;
using Lobby::LobbyDiscovery;
using Lobby::LobbyRef;
using Lobby::ServerListing;

namespace {

const ImVec4 kGreen(0.30f, 0.90f, 0.35f, 1.0f);
const ImVec4 kYellow(0.95f, 0.85f, 0.30f, 1.0f);
const ImVec4 kRed(0.95f, 0.30f, 0.30f, 1.0f);

enum Location { kLocal = 0, kLan = 1, kRemote = 2 };
enum ConnectMode { kAuto = 0, kManual = 1 };

constexpr const char* kNamePlaceholder = "Player Name / Slot Name";

// ---- Fields -----------------------------------------------------------------------------------------------------

void Save() {
    Ship::Context::GetRawInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
}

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
void DrawField(const char* label, const char* id, FieldState& field, const char* cvar, float widthChars,
               const char* hint) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    if (PlaceholderInput(id, &field.text, FitWidth(widthChars), hint)) {
        field.synced = field.text;
        CVarSetString(cvar, field.text.c_str());
        Save();
    }
}

// What the page keeps between frames: the typed lobby code and name, the Manual address boxes, the chosen seat.
struct ManualFields {
    std::string host, port, syncedAddress;
};
FieldState sCode;
FieldState sSlot;
ManualFields sManual;
std::string sSeat;
std::string sSeatFor;

void FollowFields() {
    Follow(sCode, CVAR_LOBBY_CODE);
    Follow(sSlot, CVAR_ARCHIPELIA_SLOT_NAME, CVAR_ARCHIPELIA_SLOT_NAME_DEFAULT);
}

// host[:port] <-> two boxes. "[::1]:38290" and "host" both split; anything with a scheme stays in the host box.
void SplitAddress(const std::string& address, std::string* host, std::string* port) {
    *host = address;
    port->clear();
    const size_t colon = address.rfind(':');
    if (colon == std::string::npos || colon + 1 >= address.size() || address.find("://") != std::string::npos) {
        return;
    }
    const std::string tail = address.substr(colon + 1);
    if (std::all_of(tail.begin(), tail.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) {
        *host = address.substr(0, colon);
        *port = tail;
    }
}

std::string JoinAddress(const std::string& host, const std::string& port) {
    return host.empty() ? std::string() : (port.empty() ? host : host + ":" + port);
}

// Remote has no list to browse: nothing broadcasts across the internet, so it is Manual only.
int EffectiveMode(int location) {
    return location == kRemote ? kManual : std::clamp(CVarGetInteger(CVAR_LOBBY_CONNECT_MODE, kAuto), 0, 1);
}

// ---- Auto: the lobbies around -----------------------------------------------------------------------------------

struct Pick {
    std::string address, token, name;
};
Pick sPick; // the lobby chosen in the list (not persisted: a token is only good while the lobby lives)

std::string SeatsText(const Lobby::OpenSeats& seats) {
    return seats.total > 0 ? std::to_string(seats.free) + " of " + std::to_string(seats.total) + " seats free"
                           : std::string();
}

// Keeps the pick pointing at a lobby that is still listed. A token that rotated is found again by the lobby's name.
void FollowPick(const std::vector<ServerListing>& listings) {
    if (sPick.token.empty()) {
        return;
    }
    for (const ServerListing& listing : listings) {
        if (listing.address != sPick.address || listing.state != ServerListing::State::Ok) {
            continue;
        }
        const BrowsedLobby* byName = nullptr;
        for (const BrowsedLobby& lobby : listing.lobbies) {
            if (lobby.joinToken == sPick.token) {
                return;
            }
            if (lobby.name == sPick.name && byName == nullptr) {
                byName = &lobby;
            }
        }
        if (byName != nullptr) {
            sPick.token = byName->joinToken;
        } else {
            sPick = Pick();
        }
    }
}

// The lobbies around as a table, one selectable row per lobby: name, server, engine, free seats, admission. A server
// that has not answered, failed, or holds no lobby is a line of text above the table. The list refreshes by itself
// (LobbyBrowser::kRefreshMs) while this is drawn.
void DrawAutoList(int location) {
    LobbyBrowser& browser = LobbyBrowser::Instance();
    LobbyDiscovery& discovery = LobbyDiscovery::Instance();

    // The servers to ask: this computer, or the ones heard on the network (a scan that runs as long as the page is drawn).
    std::vector<std::string> servers;
    if (location == kLocal) {
        servers.push_back("localhost:" + std::to_string(CVarGetInteger(CVAR_LOBBY_LOCAL_PORT, Lobby::kDefaultPort)));
    } else {
        if (!discovery.Running() && discovery.Error().empty()) {
            discovery.Start(true);
        }
        for (const Lobby::DiscoveredServer& found : discovery.Servers()) {
            if (found.compatible) {
                servers.push_back(found.address);
            }
        }
    }
    browser.SetServers(servers);

    const std::string scanError = location == kLan ? discovery.Error() : std::string();
    if (!scanError.empty()) {
        WrappedColored(kRed, "%s", scanError.c_str());
    }

    const std::vector<ServerListing> listings = browser.Listings();
    FollowPick(listings);
    if (listings.empty() && scanError.empty()) {
        WrappedDisabled("No Archipelia server heard on this network yet. Check the host's server runs here, or "
                        "use Manual.");
    }
    struct Row {
        const ServerListing* listing;
        const BrowsedLobby* lobby;
    };
    std::vector<Row> rows;
    for (const ServerListing& listing : listings) {
        const std::string title = listing.serverName.empty() ? listing.address : listing.serverName;
        if (listing.state == ServerListing::State::Waiting) {
            WrappedColored(kYellow, "%s: looking for lobbies...", title.c_str());
        } else if (listing.state == ServerListing::State::Failed) {
            WrappedColored(kRed, "%s: %s", title.c_str(), LobbyErrorText(listing.failure).c_str());
        } else if (listing.lobbies.empty()) {
            WrappedDisabled("%s: no lobby on this server yet.", title.c_str());
        }
        for (const BrowsedLobby& lobby : listing.lobbies) {
            rows.push_back({ &listing, &lobby });
        }
    }
    if (rows.empty()) {
        return;
    }

    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_PadOuterX;
    if (!ImGui::BeginTable("##ApLobbyList", 5, flags)) {
        return;
    }
    const float em = ImGui::GetFontSize();
    ImGui::TableSetupColumn("Lobby", ImGuiTableColumnFlags_WidthStretch, 3.0f);
    ImGui::TableSetupColumn("Server", ImGuiTableColumnFlags_WidthStretch, 2.0f);
    ImGui::TableSetupColumn("Engine", ImGuiTableColumnFlags_WidthFixed, em * 5.0f);
    ImGui::TableSetupColumn("Seats", ImGuiTableColumnFlags_WidthFixed, em * 5.0f);
    ImGui::TableSetupColumn("Admission", ImGuiTableColumnFlags_WidthFixed, em * 7.0f);
    ImGui::TableHeadersRow();
    int index = 0;
    for (const Row& row : rows) {
        const BrowsedLobby& lobby = *row.lobby;
        ImGui::PushID(index++);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        const bool selected = sPick.address == row.listing->address && sPick.token == lobby.joinToken;
        const std::string name = (lobby.name.empty() ? std::string("(no name)") : lobby.name) + "##ApLobbyRow";
        // The row spans every column, so a click anywhere on it picks the lobby. A lobby that is not open cannot be picked.
        const ImGuiSelectableFlags rowFlags =
            ImGuiSelectableFlags_SpanAllColumns | (lobby.joinable ? 0 : ImGuiSelectableFlags_Disabled);
        if (ImGui::Selectable(name.c_str(), selected, rowFlags)) {
            sPick = { row.listing->address, lobby.joinToken, lobby.name };
        }
        ImGui::BeginDisabled(!lobby.joinable);
        ImGui::TableNextColumn();
        EllipsisText(row.listing->serverName.empty() ? row.listing->address : row.listing->serverName);
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(lobby.engineAp.empty() ? "-" : lobby.engineAp.c_str());
        ImGui::TableNextColumn();
        const std::string seats =
            lobby.seats.total > 0 ? std::to_string(lobby.seats.free) + " / " + std::to_string(lobby.seats.total) : "-";
        ImGui::TextUnformatted(seats.c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(!lobby.joinable ? "not open"
                                               : (lobby.admission == "host-approval" ? "host approval" : "open"));
        ImGui::EndDisabled();
        ImGui::PopID();
    }
    ImGui::EndTable();
}

// ---- Manual: address and code -----------------------------------------------------------------------------------

void DrawManual(int location) {
    const char* stored = CVarGetString(CVAR_LOBBY_ADDRESS, "");
    const std::string address = stored == nullptr ? std::string() : stored;
    if (sManual.syncedAddress != address && !ImGui::IsAnyItemActive()) {
        SplitAddress(address, &sManual.host, &sManual.port);
        sManual.syncedAddress = address;
    }
    const bool local = location == kLocal;
    bool changed = false;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Host");
    changed |= PlaceholderInput("##ApLobbyHost", &sManual.host, FitWidth(24.0f),
                                local ? "localhost" : "Host or IP address");
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Port");
    changed |= PlaceholderInput("##ApLobbyPort", &sManual.port, FitWidth(8.0f), "38290");
    if (changed) {
        const std::string joined = JoinAddress(sManual.host, sManual.port);
        sManual.syncedAddress = joined;
        CVarSetString(CVAR_LOBBY_ADDRESS, joined.c_str());
        Save();
    }
    DrawField("Lobby code", "##ApLobbyCode", sCode, CVAR_LOBBY_CODE, 14.0f, "K7QM-4XT2");
}

// ---- The lobby that was picked or typed -------------------------------------------------------------------------

void DrawLobbyLine(const LobbyCheck& check) {
    switch (check.state) {
        case LobbyCheck::State::Checking:
            WrappedColored(kYellow, "Checking the lobby...");
            break;
        case LobbyCheck::State::Ok: {
            const Lobby::InfoReply& info = check.info;
            std::string text = info.lobbyName + "   [Archipelago " + info.engineAp + "]";
            if (info.open) {
                text += "   " + SeatsText(*info.open);
            }
            text += info.admission == "host-approval" ? "   host approval" : "   open";
            WrappedColored(info.joinable ? kGreen : kRed, "%s", text.c_str());
            if (!info.joinable) {
                WrappedColored(kRed, "This lobby is not open to join right now.");
            }
            break;
        }
        case LobbyCheck::State::Failed:
            WrappedColored(kRed, "%s", LobbyErrorText(check.failure).c_str());
            break;
        case LobbyCheck::State::Idle:
            break;
    }
}

// "Seat": the seats the lobby holds for named players, free ones only. Returns the chosen name (empty = any seat).
void DrawSeatSelect(const LobbyCheck& check, std::string* seat) {
    std::vector<std::string> free;
    if (check.state == LobbyCheck::State::Ok) {
        for (const Lobby::HeldSeat& held : check.info.seats) {
            if (held.free) {
                free.push_back(held.name);
            }
        }
    }
    if (free.empty()) {
        seat->clear();
        return;
    }
    if (std::find(free.begin(), free.end(), *seat) == free.end()) {
        seat->clear();
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Seat");
    ImGui::SetNextItemWidth(FitWidth(14.0f));
    if (ImGui::BeginCombo("##ApLobbySeat", seat->empty() ? "Any free seat" : seat->c_str())) {
        if (ImGui::Selectable("Any free seat", seat->empty())) {
            seat->clear();
        }
        for (const std::string& name : free) {
            if (ImGui::Selectable(name.c_str(), *seat == name)) {
                *seat = name;
            }
        }
        ImGui::EndCombo();
    }
}

} // namespace

bool SegmentButton(const char* label, bool selected, bool disabled, const char* disabledTip) {
    ButtonOptions options = ButtonOptions().Size(Sizes::Inline).Color(selected ? THEME_COLOR : Colors::Gray);
    options.disabled = disabled;
    options.disabledTooltip = disabledTip;
    return Button(label, options) && !selected;
}

bool PlaceholderInput(const char* id, std::string* text, float width, const char* placeholder, bool secret,
                      bool disabled) {
    InputOptions options = InputOptions().Color(THEME_COLOR).Size(ImVec2(width, 0));
    options.secret = secret;
    options.disabled = disabled;
    const bool changed = InputString(id, text, options);
    if (text->empty() && placeholder != nullptr && placeholder[0] != '\0') {
        // Drawn over the box by hand, at the text position of the box (the input is a group: the item rect is the box).
        const ImVec2 min = ImGui::GetItemRectMin();
        ImGui::GetWindowDrawList()->AddText(ImVec2(min.x + 10.0f, min.y + 6.0f),
                                            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.4f)), placeholder);
    }
    return changed;
}

void DrawLobbyConfigRows(bool locked) {
    int location = std::clamp(CVarGetInteger(CVAR_LOBBY_LOCATION, kLocal), 0, 2);
    const int mode = EffectiveMode(location);

    ImGui::BeginDisabled(locked);
    static const char* const kLocations[] = { "Local", "LAN", "Remote" };
    static const char* const kTips[] = { "A server on this computer.", "A server on the same network.",
                                         "A server on the internet." };
    BeginSpaceBetweenRow("Lobby on", SegmentsWidth(kLocations, 3));
    for (int i = kLocal; i <= kRemote; i++) {
        if (i > 0) {
            ImGui::SameLine();
        }
        const std::string label = std::string(kLocations[i]) + "##ApLobbyLocation" + std::to_string(i);
        if (SegmentButton(label.c_str(), location == i, false, "")) {
            CVarSetInteger(CVAR_LOBBY_LOCATION, i);
            Save();
            location = i;
            sPick = Pick();
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", kTips[i]);
        }
    }

    static const char* const kModes[] = { "Auto", "Manual" };
    BeginSpaceBetweenRow("Connection", SegmentsWidth(kModes, 2));
    if (SegmentButton("Auto##ApLobbyModeAuto", mode == kAuto, location == kRemote,
                      "A server on the internet is not found by itself: use Manual.")) {
        CVarSetInteger(CVAR_LOBBY_CONNECT_MODE, kAuto);
        Save();
    }
    ImGui::SameLine();
    if (SegmentButton("Manual##ApLobbyModeManual", mode == kManual, false, "")) {
        CVarSetInteger(CVAR_LOBBY_CONNECT_MODE, kManual);
        Save();
    }
    ImGui::EndDisabled();
}

void DrawNameRow(bool locked) {
    FollowFields();
    const float labelWidth = ImGui::CalcTextSize("Name").x + ImGui::GetStyle().ItemSpacing.x;
    const float width =
        std::max(ImGui::GetFontSize() * 4.0f,
                 std::min(ImGui::GetFontSize() * 20.0f, ImGui::GetContentRegionAvail().x - labelWidth));
    BeginSpaceBetweenRow("Name", width, 6.0f);
    if (PlaceholderInput("##ApNameSlot", &sSlot.text, width, kNamePlaceholder, false, locked)) {
        sSlot.synced = sSlot.text;
        CVarSetString(CVAR_ARCHIPELIA_SLOT_NAME, sSlot.text.c_str());
        Save();
    }
}

LobbyChoice DrawLobbyConnect(bool active, const Lobby::LobbyView& view) {
    FollowFields();

    int location = std::clamp(CVarGetInteger(CVAR_LOBBY_LOCATION, kLocal), 0, 2);
    const int mode = EffectiveMode(location);

    LobbyChoice choice;
    choice.name = sSlot.text;
    LobbyBrowser& browser = LobbyBrowser::Instance();

    if (!active) {
        browser.Touch();
        if (mode == kAuto) {
            DrawAutoList(location);
        } else {
            browser.SetServers({}); // nothing is listed in Manual: no browsing traffic
            DrawManual(location);
        }
        Spacer(4.0f);
    }

    // What is being joined.
    if (mode == kAuto) {
        choice.address = sPick.address;
        choice.lobby.joinToken = sPick.token;
        choice.lobbyLabel = sPick.name;
    } else {
        std::string host, port;
        const char* stored = CVarGetString(CVAR_LOBBY_ADDRESS, "");
        SplitAddress(stored == nullptr ? std::string() : stored, &host, &port);
        if (host.empty() && location == kLocal) {
            host = "localhost";
        }
        choice.address = JoinAddress(host, port);
        const std::optional<std::string> normalized = Lobby::NormalizeLobbyCode(sCode.text);
        choice.lobby.code = normalized ? *normalized : std::string();
        choice.lobbyLabel = sCode.text;
    }

    if (active) {
        // The live session decides what is shown (it may have been started without this page: the autotest), never the draft.
        const Lobby::LobbyMode::JoinTarget target = Lobby::LobbyMode::CurrentTarget();
        choice.address = target.address;
        choice.lobby = target.lobby;
        if (!view.lobbyName.empty()) {
            choice.lobbyLabel = view.lobbyName;
        } else if (!target.lobby.code.empty()) {
            choice.lobbyLabel = target.lobby.code;
        } else {
            choice.lobbyLabel = target.lobby.ByToken() ? "joined by link" : std::string(); // never print the token
        }
    } else {
        // Check the lobby: its name, seats and whether it is open. Only with an address and a usable code or token.
        const bool known = !choice.address.empty() && (choice.lobby.ByToken() || !choice.lobby.code.empty());
        browser.Check(known ? choice.address : std::string(), known ? choice.lobby : LobbyRef());
        const LobbyCheck check = browser.CheckState();
        if (known) {
            DrawLobbyLine(check);
        } else if (mode == kAuto) {
            WrappedDisabled("Pick a lobby from the list.");
        }
        const std::string seatFor = choice.address + "|" + choice.lobby.code + "|" + choice.lobby.joinToken;
        if (seatFor != sSeatFor) {
            sSeat.clear();
            sSeatFor = seatFor;
        }
        DrawSeatSelect(check, &sSeat);
        choice.seat = sSeat;
    }

    if (mode == kAuto && choice.lobby.joinToken.empty()) {
        choice.missing = "Pick a lobby from the list, or switch to Manual and type a lobby code.";
    } else if (mode == kManual && choice.address.empty()) {
        choice.missing = "Enter the server address.";
    } else if (mode == kManual && choice.lobby.code.empty()) {
        choice.missing = "Enter the lobby code (8 letters and digits, like K7QM-4XT2).";
    } else if (choice.name.empty()) {
        choice.missing = "Enter your player name.";
    }
    choice.ready = choice.missing.empty();
    return choice;
}

} // namespace Archipelia
