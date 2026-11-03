#pragma once

// Archipelia lobby client, the pure state machine. No sockets, no files, no clock, no threads, no logging: a message
// goes in with the current LobbyState, a new LobbyState and the Effects to run come out (Step). LobbyClient runs the
// effects, tests/lobby feeds the lobby-protocol fixtures through the same functions.
//
// Phases (the transition table is at the top of LobbySession.cpp):
//   Idle -> Info -> Hello -> Uploading -> Pending -> Ready -> Started, and Failed from anywhere.

#ifdef __cplusplus

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "LobbyMessages.h"

namespace Archipelia::Lobby {

enum class LobbyPhase {
    Idle,      // not started, or left
    Info,      // lobby.info sent, waiting for the reply
    Hello,     // hello sent, waiting for welcome
    Uploading, // welcomed, files (world first, then YAML) still to send
    Pending,   // files sent, the host has not approved yet, or an own slot is not `ok` yet (checking, waiting for consent)
    Ready,     // approved, files sent and every own slot `ok` (ready sent when the lobby is open): waiting for the host to start
    Started,   // lobby.started received: the room is known
    Failed,    // fatal error, refusal, removal, lobby ended or connection lost: see LobbyState::failure
};

const char* ToString(LobbyPhase value);

// An error the player can read. `code` is a protocol error code or one of this client's own (closed-early,
// connection-failed, connection-lost, tls-certificate-rejected, upload-failed, bad-frame, forbidden).
struct Problem {
    std::string code;
    std::string message;
    std::string field;
    std::string slot;
    std::string lobbyAp;
    int retryAfter = 0;
};

struct StartedRoom {
    std::string address;      // host:port as the server states it
    std::string localAddress; // 127.0.0.1:<port>, use it when the lobby was joined through a loopback address
    RoomTls tls = RoomTls::Auto;
    std::string password; // secret: never log
    std::string slotName; // our slot in the room
    std::string seed;
    std::string roomUrl;
};

struct UploadCursor {
    std::string sha256;
    UploadKind kind = UploadKind::World;
    int64_t size = 0;
    int seq = 0; // seq of the upload.begin in flight
    int attempt = 0;
};

struct OwnSlot {
    std::string name;
    std::string game;
    SlotStatus status = SlotStatus::Uploading;
    std::string reason;
};

// Why the own slots are not all `ok` yet, for the player ("waiting for the host to allow this world", "the host is
// checking the world"); empty when they are all ok, or while they are only uploading.
std::string SlotWaitNote(const std::vector<OwnSlot>& slots);

struct LobbyState {
    std::shared_ptr<const HelloData> plan;
    bool preflight = true; // ask lobby.info first (a fresh join only)
    LobbyPhase phase = LobbyPhase::Idle;
    bool active = false; // NewSession makes it true, Leave false: a left session ignores late frames and closes

    // per connection
    int nextSeq = 1;
    bool welcomed = false;
    bool stateSeen = false;      // first lobby.state after welcome seen
    bool uploadsStarted = false;
    bool uploadsDone = false;
    std::vector<std::string> queue; // hashes still to upload, in the order of the last `need`
    std::optional<UploadCursor> current;
    int readySeq = 0;
    bool readySent = false;
    bool readyRetried = false;

    // per membership (kept across reconnects)
    std::string token; // secret: never log
    bool forgetToken = false; // the stored token is dead (or we left): the owner must drop its copy
    int attempts = 0;
    bool reconnecting = false;
    std::string memberId;
    std::string lobbyName;
    std::string lobbyAp;
    Admission admission = Admission::Pending;
    Trust trust = Trust::Verified;
    ServerPhase serverPhase = ServerPhase::Open;
    Limits limits;
    bool resumed = false;
    bool ownReady = false;
    std::vector<OwnSlot> slots;
    int othersApproved = -1;
    int othersPending = -1;
    int uploadsTotal = 0;
    int uploadsFinished = 0;
    std::string progressStep;
    double progress = 0;
    std::string generationFailure; // lobby.failed message, cleared by the next progress
    bool roomHosting = false;
    std::optional<StartedRoom> room;
    std::optional<Problem> problem; // last non-fatal error
    std::optional<Problem> failure; // why the phase is Failed
    // The lobby failed to generate or host the multiworld (lobby.failed, or a failed lobby.state / lobby.progress).
    // Not terminal: the host can start again, so the phase stays and a later lobby.started still takes it to Started.
    // Cleared by the next lobby.progress that is not a failure, and by lobby.started.
    std::optional<Problem> lastFailure;
};

// Something the owner of the connection has to do after a transition.
struct Effect {
    enum class Kind {
        Send,         // send `frame` as one text frame
        StreamUpload, // send the upload.chunk frames of file `sha256` from `offset` (LobbyUploads builds them)
        ReconnectIn,  // open a new connection after `delaySec`, then call OnConnected
        Close,        // close the connection (and stop any upload stream)
        RoomReady,    // state.room holds an address to hand to the Archipelago client (again, if the room moved)
    };
    Kind kind = Kind::Send;
    nlohmann::json frame;
    std::string sha256;
    int64_t offset = 0;
    int delaySec = 0;
};

struct Step {
    LobbyState state;
    std::vector<Effect> effects;
};

inline constexpr int kMaxReconnects = 5;

// A new idle session. `plan` must have passed ValidateHello. preflight = send lobby.info before hello.
LobbyState NewSession(std::shared_ptr<const HelloData> plan, bool preflight);

// The transport opened (first connection or a reconnect): sends lobby.info or hello (with the stored token).
Step OnConnected(const LobbyState& state);
// The connection closed or never opened. closeCode 0 = none (connect failed). Asks for a reconnect when it can resume.
Step OnClosed(const LobbyState& state, int closeCode, bool opened);
// A local failure the transport found (for example the TLS certificate was rejected). Ends the session.
Step Abort(const LobbyState& state, Problem problem);
// The server sent something that did not parse: kept as the last problem, the session goes on.
Step OnBadFrame(const LobbyState& state, const std::string& field);
// The player leaves: sends `leave`, drops the token, closes. Phase goes back to Idle.
Step Leave(const LobbyState& state);

// One transition function per server message type (OnInfoReply, OnWelcome, OnError, OnAdmission, OnLobbyState,
// OnProgress, OnStarted, OnLobbyFailed, OnRoomStatus, OnSlotsOk, OnUploadReady, OnUploadDone) behind this dispatch.
Step Reduce(const LobbyState& state, const ServerMessage& message);

// What a screen may show. Holds no secret (no token, no room password).
struct LobbyView {
    LobbyPhase phase = LobbyPhase::Idle;
    Admission admission = Admission::Pending;
    Trust trust = Trust::Verified;
    ServerPhase serverPhase = ServerPhase::Open;
    std::string lobbyName;
    std::string lobbyAp;
    std::string memberId;
    bool hasToken = false;
    bool reconnecting = false;
    int uploadsTotal = 0;
    int uploadsFinished = 0;
    std::vector<OwnSlot> slots;
    std::string slotWait; // SlotWaitNote(slots) once approved: why the Pending phase goes on
    int othersApproved = -1;
    int othersPending = -1;
    std::string progressStep;
    double progress = 0;
    std::string generationFailure;
    std::string roomAddress;
    bool roomHosting = false;
    std::optional<Problem> problem;
    std::optional<Problem> failure;
    std::optional<Problem> lastFailure; // a failed generation the host may retry: the session goes on
};

LobbyView ViewOf(const LobbyState& state);

} // namespace Archipelia::Lobby

#endif // __cplusplus
