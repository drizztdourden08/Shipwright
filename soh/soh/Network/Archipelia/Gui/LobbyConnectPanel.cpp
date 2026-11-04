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
#include "soh/Network/Archipelia/Gui/LobbySummary.h"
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
    InputOptions options = InputOptions().Color(THEME_COLOR).Size(ImVec2(FitWidth(widthChars), 0));
    options.placeholder = hint;
    if (InputString(id, &field.text, options)) {
        field.synced = field.text;
        CVarSetString(cvar, field.text.c_str());
        Save();
    }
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

// ---- Auto: the lobbies around -----------------------------------------------------------------------------------

struct Pick {
    std::string address, token, name;
};
Pick sPick; // the lobby chosen in the list (not persisted: a token is only good while the lobby lives)

std::string SeatsText(const Lobby::OpenSeats& seats) {
    return seats.total > 0 ? std::to_string(seats.free) + " of " + std::to_string(seats.total) + " seats free"
                           : std::string();
}

std::string RowText(const BrowsedLobby& lobby) {
    std::string text = lobby.name;
    if (!lobby.engineAp.empty()) {
        text += "   [Archipelago " + lobby.engineAp + "]";
    }
    const std::string seats = SeatsText(lobby.seats);
    if (!seats.empty()) {
        text += "   " + seats;
    }
    text += lobby.admission == "host-approval" ? "   host approval" : "   open";
    if (!lobby.joinable) {
        text += "   (not open to join)";
    }
    return text;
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

void DrawListing(const ServerListing& listing) {
    const std::string title = listing.serverName.empty() ? listing.address : listing.serverName;
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(title.c_str());
    ImGui::PopTextWrapPos();
    // The address follows the name when both fit on the line, else it goes below.
    if (ImGui::CalcTextSize(title.c_str()).x + ImGui::GetStyle().ItemSpacing.x +
            ImGui::CalcTextSize(listing.address.c_str()).x <= ImGui::GetContentRegionAvail().x) {
        ImGui::SameLine();
    }
    WrappedDisabled("%s", listing.address.c_str());
    ImGui::Indent();
    if (listing.state == ServerListing::State::Waiting) {
        WrappedColored(kYellow, "Looking for lobbies...");
    } else if (listing.state == ServerListing::State::Failed) {
        ImGui::PushTextWrapPos(0.0f);
        // A server that is simply not running (Local) is not an error worth red; the text says what to do.
        WrappedColored(kRed, "%s", LobbyErrorText(listing.failure).c_str());
        ImGui::PopTextWrapPos();
    } else if (listing.lobbies.empty()) {
        WrappedDisabled("No lobby on this server yet.");
    }
    int index = 0;
    for (const BrowsedLobby& lobby : listing.lobbies) {
        ImGui::PushID(index++);
        const bool selected = sPick.address == listing.address && sPick.token == lobby.joinToken;
        const ImGuiSelectableFlags flags = lobby.joinable ? 0 : ImGuiSelectableFlags_Disabled;
        // The text wraps inside the column: the row is a Selectable as tall as the wrapped text, with the text on top.
        const std::string text = RowText(lobby);
        const float wrap = ImGui::GetContentRegionAvail().x;
        const ImVec2 textSize = ImGui::CalcTextSize(text.c_str(), nullptr, false, wrap);
        const ImVec2 rowStart = ImGui::GetCursorPos();
        if (ImGui::Selectable("##ApLobbyRow", selected, flags, ImVec2(0, textSize.y))) {
            sPick = { listing.address, lobby.joinToken, lobby.name };
        }
        const ImVec2 rowEnd = ImGui::GetCursorPos();
        ImGui::SetCursorPos(rowStart);
        ImGui::PushTextWrapPos(rowStart.x + wrap);
        if (lobby.joinable) {
            ImGui::TextUnformatted(text.c_str());
        } else {
            ImGui::TextDisabled("%s", text.c_str());
        }
        ImGui::PopTextWrapPos();
        ImGui::SetCursorPos(rowEnd);
        ImGui::PopID();
    }
    ImGui::Unindent();
}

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

    ButtonOptions refresh = ButtonOptions().Size(Sizes::Inline).Color(THEME_COLOR);
    refresh.tooltip = "Asks the servers again now. The list also refreshes by itself every few seconds.";
    if (Button("Refresh##ApLobbyRefresh", refresh)) {
        if (location == kLan && !discovery.Running()) {
            discovery.Start(true);
        }
        browser.RefreshNow();
    }
    if (browser.Loading()) {
        ImGui::SameLine();
        WrappedColored(kYellow, "Refreshing...");
    }

    const std::string scanError = location == kLan ? discovery.Error() : std::string();
    if (!scanError.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        WrappedColored(kRed, "%s", scanError.c_str());
        ImGui::PopTextWrapPos();
    }

    const std::vector<ServerListing> listings = browser.Listings();
    FollowPick(listings);
    if (listings.empty() && scanError.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        WrappedDisabled("No Archipelia server heard on this network yet. Check the host's server runs here, or "
                            "use Manual.");
        ImGui::PopTextWrapPos();
    }
    for (const ServerListing& listing : listings) {
        DrawListing(listing);
    }
}

// ---- Manual: address and code -----------------------------------------------------------------------------------

struct ManualFields {
    std::string host, port, syncedAddress;
};

void DrawManual(int location, FieldState& code, ManualFields& manual) {
    const char* stored = CVarGetString(CVAR_LOBBY_ADDRESS, "");
    const std::string address = stored == nullptr ? std::string() : stored;
    if (manual.syncedAddress != address && !ImGui::IsAnyItemActive()) {
        SplitAddress(address, &manual.host, &manual.port);
        manual.syncedAddress = address;
    }
    const bool local = location == kLocal;
    bool changed = false;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Address");
    // Host and port share one row, together no wider than the column.
    const float portWidth = FitWidth(6.0f);
    const float hostWidth =
        std::max(ImGui::GetFontSize() * 4.0f, FitWidth(20.0f) - portWidth - ImGui::GetStyle().ItemSpacing.x);
    InputOptions hostOptions = InputOptions().Color(THEME_COLOR).Size(ImVec2(hostWidth, 0));
    hostOptions.placeholder = local ? "localhost" : "Host or IP address";
    changed |= InputString("##ApLobbyHost", &manual.host, hostOptions);
    ImGui::SameLine();
    InputOptions portOptions = InputOptions().Color(THEME_COLOR).Size(ImVec2(portWidth, 0));
    portOptions.placeholder = "38290";
    changed |= InputString("##ApLobbyPort", &manual.port, portOptions);
    if (changed) {
        const std::string joined = JoinAddress(manual.host, manual.port);
        manual.syncedAddress = joined;
        CVarSetString(CVAR_LOBBY_ADDRESS, joined.c_str());
        Save();
    }
    DrawField("Lobby code", "##ApLobbyCode", code, CVAR_LOBBY_CODE, 14.0f, "K7QM-4XT2");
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
            ImGui::PushTextWrapPos(0.0f);
            WrappedColored(info.joinable ? kGreen : kRed, "%s", text.c_str());
            if (!info.joinable) {
                WrappedColored(kRed, "This lobby is not open to join right now.");
            }
            ImGui::PopTextWrapPos();
            break;
        }
        case LobbyCheck::State::Failed:
            ImGui::PushTextWrapPos(0.0f);
            WrappedColored(kRed, "%s", LobbyErrorText(check.failure).c_str());
            ImGui::PopTextWrapPos();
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

LobbyChoice DrawLobbyConnect(bool active, const Lobby::LobbyView& view) {
    static FieldState sCode;
    static FieldState sSlot;
    static ManualFields sManual;
    static std::string sSeat;
    static std::string sSeatFor;
    Follow(sCode, CVAR_LOBBY_CODE);
    Follow(sSlot, CVAR_ARCHIPELIA_SLOT_NAME, CVAR_ARCHIPELIA_SLOT_NAME_DEFAULT);

    int location = std::clamp(CVarGetInteger(CVAR_LOBBY_LOCATION, kLocal), 0, 2);
    // Remote has no list to browse: nothing broadcasts across the internet, so it is Manual only.
    const int mode = location == kRemote ? kManual : std::clamp(CVarGetInteger(CVAR_LOBBY_CONNECT_MODE, kAuto), 0, 1);

    LobbyChoice choice;
    choice.name = sSlot.text;
    LobbyBrowser& browser = LobbyBrowser::Instance();

    if (!active) {
        browser.Touch();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Lobby on");
        ImGui::SameLine();
        static const char* const kLocations[] = { "Local", "LAN", "Remote" };
        static const char* const kTips[] = { "A server on this computer.", "A server on the same network.",
                                             "A server on the internet." };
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

        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Connection");
        ImGui::SameLine();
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
        Spacer(4.0f);

        if (mode == kAuto) {
            DrawAutoList(location);
        } else {
            browser.SetServers({}); // nothing is listed in Manual: no browsing traffic
            DrawManual(location, sCode, sManual);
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
        DrawSessionValues(choice.address, choice.lobbyLabel, choice.name);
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
        DrawField("Name", "##ApLobbySlot", sSlot, CVAR_ARCHIPELIA_SLOT_NAME, 20.0f, kNamePlaceholder);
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
