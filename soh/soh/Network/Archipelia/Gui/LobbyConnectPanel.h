#pragma once

#ifdef __cplusplus

#include <algorithm>
#include <string>

#include <imgui.h>

#include "soh/Network/Archipelia/Lobby/LobbyMessages.h"
#include "soh/Network/Archipelia/Lobby/LobbySession.h"

namespace Archipelia {

// What the connection part of the Lobby page has gathered: where to join, which lobby, as whom.
struct LobbyChoice {
    std::string address;       // host[:port]; empty until the page knows one
    Lobby::LobbyRef lobby;     // a code (Manual) or the join token of the picked lobby (Auto)
    std::string lobbyLabel;    // for the read-only session values: the code, or the name of the picked lobby
    std::string name;          // the player / slot name (shared with the Options page)
    std::string seat;          // a seat the lobby holds for this player; empty = any free seat
    bool ready = false;        // the page has everything a join needs (the YAML aside)
    std::string missing;       // when not ready: what is missing, as a short sentence
};

// The connection hierarchy of the Lobby page, as RotP has it:
//   Lobby on:   Local | LAN | Remote          (DrawLobbyConfigRows, left panel)
//   Connection: Auto | Manual                 (the same panel; Remote has Manual only)
//   Name                                      (DrawNameRow, the same panel, both connection types)
// and in the big container on the right (DrawLobbyConnect):
//     Auto:   the lobbies of the servers around, refreshed every few seconds; pick one
//     Manual: address (host and port) and lobby code
//   then, for both: the lobby that was picked or typed and a Seat select when the lobby holds seats.
// While a lobby session runs (`active`) nothing is drawn in the container; the choice is read from the live session
// (`view` and LobbyMode::CurrentTarget), not from the draft.

// Lobby on and Connection rows, label on the left and the segments at the right edge. `locked` greys them out.
void DrawLobbyConfigRows(bool locked);

// The Name row (the player / slot name CVar), label on the left and the box at the right edge. Both connection types.
void DrawNameRow(bool locked);

// The container of the Lobby page (list or fields, the lobby that was picked, the seat) and what the page has
// gathered. Draws into the current region; call it in every frame the page is shown (that is what keeps the list
// fresh, Lobby/LobbyBrowser.h).
LobbyChoice DrawLobbyConnect(bool active, const Lobby::LobbyView& view);

// One button of a segmented choice (the selected one in the theme colour, the others grey). True when an unselected,
// enabled segment was pressed. Used by the lobby connection rows and the mode switch of the Archipelia page.
bool SegmentButton(const char* label, bool selected, bool disabled, const char* disabledTip);

// A text box `width` pixels wide with a placeholder drawn inside it while it is empty (UIWidgets::InputString draws
// its own at a fixed x, which is wrong for a box that is not at the left edge of the window). True when the text
// changed.
bool PlaceholderInput(const char* id, std::string* text, float width, const char* placeholder, bool secret = false,
                      bool disabled = false);

// `chars` characters wide, but never wider than what is left of the region.
inline float FitWidth(float chars) {
    return std::min(ImGui::GetFontSize() * chars, ImGui::GetContentRegionAvail().x);
}

} // namespace Archipelia

#endif // __cplusplus
