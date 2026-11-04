#pragma once

// Lobby mode of the Archipelia integration: join an Archipelia lobby by its code, upload the world and the player
// YAML, wait for the host, and when the lobby starts hand the room address, slot and password to the Archipelago
// client exactly like Server mode does (ApClient::Connect). ArchipeliaService reaches this file only through
// GetStatus() and Leave(); the menu calls Start() with the lobby fields.
//
// Everything here runs on the game thread. State() and Poll() drive the network queue, and a frame hook does the same
// during play, so a screen that shows State() needs no extra pump.

#ifdef __cplusplus

#include <string>
#include <vector>

#include "LobbySession.h"
#include "soh/Network/Archipelia/ArchipeliaService.h"

namespace Archipelia::Lobby::LobbyMode {

// Joins the lobby `code` on `address` (host[:port], ws:// and wss:// accepted) as `slot`, playing the player YAML
// `yaml`. `displayName` is what the other members see (empty = the slot name). Returns false, and LastError() says
// why, when the arguments or the bundled apworld are unusable.
// The apworld and its Sigstore bundle come from the archipelia/ folder next to the game, through the builds manifest
// oot_soh.apworld.json (the build for the client's Archipelago version).
// When a seat was saved for this same address and code (CVars in LobbyCVars.h), the join resumes it with the saved
// member token instead of joining as a new member.
bool Start(const std::string& address, const std::string& code, const std::string& slot, const std::string& yaml,
           const std::string& displayName = std::string());

// Everything a join needs. `lobby` is a code (typed in) or a join token (picked from the browsed list of a server).
// `seat` is the name of a seat the lobby holds for this player (the Seat select); empty = any free seat.
struct JoinRequest {
    std::string address;
    LobbyRef lobby;
    std::string slot, yaml, displayName, seat;
};
bool Start(const JoinRequest& request);

// Where the last Start() joined: the server address and the lobby reference (code or join token) it used. Read it
// while a session runs to show the live values; it does not depend on what the Connect page has typed or picked.
struct JoinTarget {
    std::string address;
    LobbyRef lobby;
};
JoinTarget CurrentTarget();

// True when a seat saved by an earlier run (or this one) can be resumed for this address and lobby.
bool HasSavedSeat(const std::string& address, const LobbyRef& lobby);
bool HasSavedSeat(const std::string& address, const std::string& code);

// Leaves the lobby (token dropped, saved seat deleted). Also forgets a saved seat when no session is running.
// keepRoom = false (the default) also disconnects the Archipelago client if the room had been handed to it.
// keepRoom = true leaves only the lobby: the room runs on its own, so the Archipelago connection stays until
// DisconnectRoom() (the Lobby panel's Leave does this, the Server panel's Disconnect does not).
void Leave(bool keepRoom = false);

// True while the Archipelago client holds a room that this lobby handed over, with or without a lobby session.
bool HasRoom();

// Disconnects the Archipelago client from the room that the lobby handed over.
void DisconnectRoom();

// What the player should be told about the saved seat since the last call (a dead token cleared, a fresh join after a
// server restart, a closed lobby). Plain sentences, oldest first, each given once.
std::vector<std::string> TakeNotices();

// What the screen shows. Pumps the network first.
LobbyView State();

// Pumps the network and hands a started room to the Archipelago client. Safe to call every frame.
void Poll();

// Why Start refused, else why the join failed (as a sentence with what to do, Gui/ErrorTexts.h), else why the room
// connection failed, else empty.
std::string LastError();

// Lobby phases mapped to the service's status; after the hand-off it is the Archipelago client's status.
Status GetStatus();

} // namespace Archipelia::Lobby::LobbyMode

#endif // __cplusplus
