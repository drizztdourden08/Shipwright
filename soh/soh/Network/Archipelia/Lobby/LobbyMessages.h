#pragma once

// Archipelia lobby protocol v1 (X:/archipelia/packages/lobby-protocol/README.md): typed frames.
//
// Server frames are parsed into structs and checked for the fields this client reads (unknown fields are ignored, an
// unknown or not needed type is reported as Ignored, never as an error). Client frames are built as nlohmann json.
// Pure code: no I/O, no logging, no game headers. Encoders and checks are in LobbyMessages.cpp, the parser of server
// frames in LobbyParse.cpp; both build in tests/lobby.

#ifdef __cplusplus

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

namespace Archipelia::Lobby {

inline constexpr const char* kProtocolName = "archipelia-lobby";
inline constexpr int kProtocolVersion = 1;
inline constexpr int kDefaultPort = 38290;
inline constexpr const char* kLobbyPath = "/archipelia/lobby";
inline constexpr int64_t kPreWelcomeMaxBytes = 65536; // size limit of every frame before `welcome`

enum class ServerPhase { Open, Locked, Generating, Hosting, Closed, Failed }; // lobby.phase on the wire
enum class Admission { Pending, Approved, Refused, Removed };
enum class Trust { Verified, Unlisted };
enum class SlotStatus { Uploading, Checking, WaitingConsent, Ok, Refused };
enum class RoomTls { Yes, No, Auto };
enum class UploadKind { World, Yaml };

const char* ToString(ServerPhase value);
const char* ToString(Admission value);
const char* ToString(UploadKind value);

struct Limits {
    int64_t maxMessageBytes = 1048576;
    int64_t chunkBytes = 262144;
    int64_t maxWorldBytes = 67108864;
    int64_t maxYamlBytes = 262144;
    int64_t maxMemberBytes = 134217728;
};

// ---------------------------------------------------------------------------------------------------------------------
// Client frames
// ---------------------------------------------------------------------------------------------------------------------

struct ClientInfo {
    std::string id;       // [a-z0-9][a-z0-9-]{1,63}
    std::string name;
    std::string version;  // SemVer
    std::string build;    // optional
    std::string os;       // windows, macos, linux, android, web, other
    std::string arch;     // x64, arm64, other
    std::string homepage; // optional, https
};

struct WorldEntry {
    std::string game;
    std::string module;
    std::string worldVersion;
    std::string sha256;
    int64_t size = 0;
    nlohmann::json proofBundle; // Sigstore bundle; null = no proof (the member is "unlisted")
};

struct SlotEntry {
    std::string name;
    std::string game;
    std::string yamlSha256;
    int64_t yamlSize = 0;
};

// How a client names the lobby it asks about or joins: the lobby code, or the join token a browse reply gave (never
// both). A lobby the host shows on the network has a join token; a hidden one is reached by its code only.
struct LobbyRef {
    std::string code;      // "XXXX-XXXX"
    std::string joinToken; // 43 characters, base64url
    bool ByToken() const { return !joinToken.empty(); }
};

// Everything `hello` and `lobby.info` say about this client. Immutable once a session starts.
struct HelloData {
    std::string lobbyCode; // "XXXX-XXXX"; empty when joining by joinToken
    std::string joinToken; // set instead of lobbyCode to join a lobby found by lobby.browse
    ClientInfo client;
    std::string displayName;
    std::string archipelagoVersion; // X.Y.Z, must equal the lobby's engine.ap
    std::vector<std::string> capabilities;
    std::vector<WorldEntry> worlds;
    std::vector<SlotEntry> slots;
    std::string seat; // optional: a seat the host held for this player (lobby.info.reply seats)
    LobbyRef Ref() const { return LobbyRef{ lobbyCode, joinToken }; }
};

// "K7QM-4XT2" for any spelling the protocol accepts (case, one optional dash, Crockford aliases I/L/O); nullopt else.
std::optional<std::string> NormalizeLobbyCode(const std::string& input);

// True for a join token the protocol accepts: 43 characters of the base64url alphabet.
bool IsJoinToken(const std::string& input);

// Empty when the hello would pass the server's mandatory metadata check, else "<field>: <what is wrong>".
std::string ValidateHello(const HelloData& data);

nlohmann::json EncodeLobbyInfo(const HelloData& data, int seq);
nlohmann::json EncodeLobbyInfo(const LobbyRef& lobby, int seq); // a lobby.info probe, without a hello behind it
nlohmann::json EncodeLobbyBrowse(int seq);
nlohmann::json EncodeHello(const HelloData& data, const std::string& resumeToken, int seq);
nlohmann::json EncodeReady(bool ready, int seq);
nlohmann::json EncodeLeave();
nlohmann::json EncodeUploadBegin(const std::string& sha256, UploadKind kind, int64_t size, int seq);
nlohmann::json EncodeUploadChunk(const std::string& sha256, int64_t offset, const std::string& base64Data);

// ---------------------------------------------------------------------------------------------------------------------
// Server frames
// ---------------------------------------------------------------------------------------------------------------------

struct HeldSeat {
    std::string name;
    bool free = false;
};

struct OpenSeats {
    int total = 0;
    int free = 0;
};

struct InfoReply {
    std::string lobbyName;
    std::string engineAp;
    ServerPhase phase = ServerPhase::Open;
    bool joinable = false;
    std::string admission; // "open" or "host-approval"
    bool allowUnlisted = false;
    std::vector<HeldSeat> seats;      // seats the host held for named players; empty when it holds none
    std::optional<OpenSeats> open;    // absent on a server older than 1.5.0
    Limits limits;
};

struct Welcome {
    std::string lobbyId;
    std::string lobbyName;
    std::string engineAp;
    ServerPhase phase = ServerPhase::Open;
    std::string memberId;
    std::string token; // secret: never log
    Admission admission = Admission::Pending;
    Trust trust = Trust::Verified;
    bool resumed = false;
    std::vector<std::string> need;
    Limits limits;
};

struct ErrorMsg {
    std::optional<int> re;
    std::string code;
    std::string message;
    bool fatal = false;
    std::string field;
    std::string slot;
    int retryAfter = 0;
    std::string lobbyAp;
};

struct AdmissionMsg {
    Admission state = Admission::Pending;
    std::string reason;
};

struct StateSlot {
    std::string name;
    std::string game;
    SlotStatus status = SlotStatus::Uploading;
    std::string reason;
};

struct StateMember {
    std::string id;
    Admission admission = Admission::Pending;
    bool ready = false;
    std::vector<StateSlot> slots;
};

struct LobbyStateMsg {
    int64_t rev = 0;
    ServerPhase phase = ServerPhase::Open;
    std::vector<StateMember> members;
    int othersApproved = -1; // -1 when the frame has no `others`
    int othersPending = -1;
};

struct ProgressMsg {
    ServerPhase phase = ServerPhase::Generating;
    std::string step;
    double fraction = 0;
};

struct StartedSlot {
    std::string name;
    std::string game;
    int team = 0;
};

struct StartedMsg {
    std::string seed;
    std::string engineAp;
    std::string address; // "host:port"
    std::string host;
    int port = 0;
    RoomTls tls = RoomTls::Auto;
    std::string password; // secret: never log; empty = no password
    std::string localAddress; // optional, 127.0.0.1:<port>
    std::string roomUrl;
    std::vector<StartedSlot> slots;
};

struct FailedMsg {
    std::string stage;
    std::string message;
};

struct RoomStatusMsg {
    bool hosting = false; // false = "stopped"
    std::string address;  // optional
};

struct SlotsOkMsg {
    std::vector<std::string> need;
};

struct UploadReadyMsg {
    std::string sha256;
    int64_t offset = 0;
};

struct UploadDoneMsg {
    std::string sha256;
    bool ok = false;
};

// One lobby of a lobby.browse.reply: a lobby the host chose to show on the network.
struct BrowsedLobby {
    std::string name;
    std::string joinToken;
    std::string engineAp;
    std::string admission; // "open" or "host-approval"
    bool allowUnlisted = false;
    bool joinable = false;
    OpenSeats seats;
};

struct BrowseReply {
    std::string serverName;
    std::string serverVersion;
    std::vector<BrowsedLobby> lobbies;
};

// What a probe connection (lobby.browse or lobby.info) can get back. A server older than 1.5.0 answers lobby.browse
// with a fatal bad-message error and a close; that is an Error here, and the caller says "this server cannot list".
struct ProbeOutcome {
    enum class Kind { Browse, Info, Error, Ignored, Invalid };
    Kind kind = Kind::Ignored;
    BrowseReply browse;
    InfoReply info;
    ErrorMsg error;
    std::string problem; // Invalid: which field is wrong
};

ProbeOutcome ParseProbeFrame(const std::string& text);

using ServerMessage = std::variant<InfoReply, Welcome, ErrorMsg, AdmissionMsg, LobbyStateMsg, ProgressMsg, StartedMsg,
                                   FailedMsg, RoomStatusMsg, SlotsOkMsg, UploadReadyMsg, UploadDoneMsg>;

struct ParseOutcome {
    enum class Kind { Message, Ignored, Invalid };
    Kind kind = Kind::Ignored;
    ServerMessage message; // valid when kind == Message
    std::string problem;   // valid when kind == Invalid: which field is wrong
};

// Text frame -> message. Unknown types, lobby.browse.reply (ParseProbeFrame reads it) and file.chunk/file.done are
// Ignored.
ParseOutcome ParseServerMessage(const std::string& text);
ParseOutcome ParseServerMessage(const nlohmann::json& frame);

} // namespace Archipelia::Lobby

#endif // __cplusplus
