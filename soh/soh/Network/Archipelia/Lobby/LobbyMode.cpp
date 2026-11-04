#include "LobbyMode.h"

#include <filesystem>
#include <map>
#include <memory>
#include <vector>

#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>
#include <ship/window/gui/Gui.h>
#include <spdlog/spdlog.h>

#include "LobbyClient.h"
#include "LobbyUploads.h"
#include "LobbySeat.h"
#include "WorldProof.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Network/Archipelia/Archipelago/ApClient.h"
#include "soh/Network/Archipelia/Gui/ErrorTexts.h"
#include "soh/ShipInit.hpp"
#include "variables.h"

namespace Archipelia::Lobby::LobbyMode {

namespace {

// The Archipelago version the lobby must run: the apworld's minimum (tools/apworld/apworld.lock.json). The lobby
// refuses any other version, and this client says so before it uploads anything.
constexpr const char* kClientArchipelagoVersion = "0.6.7";
constexpr const char* kClientId = "soh-archipelia";
constexpr const char* kClientIdUnsigned = "soh-archipelia-unsigned"; // no Sigstore proof: not a registry id
constexpr const char* kClientName = "Ship of Harkinian";

LobbyClient sClient;
std::string sError;
bool sStarted = false;
std::string sHandedUri;    // what was given to the Archipelago client, to not hand the same room twice
std::string sHandedSlot;
bool sHandedOff = false;
std::map<std::string, std::string> sPins; // address -> certificate fingerprint trusted for this process
std::string sAddress;                      // the address of the running session, key into sPins

const char* PlatformOs() {
#if defined(_WIN32)
    return "windows";
#elif defined(__APPLE__)
    return "macos";
#elif defined(__linux__)
    return "linux";
#else
    return "other";
#endif
}

const char* PlatformArch() {
#if defined(__x86_64__) || defined(_M_X64)
    return "x64";
#elif defined(__aarch64__) || defined(_M_ARM64)
    return "arm64";
#else
    return "other";
#endif
}

std::filesystem::path ArchipeliaDir() {
    const std::string schema = Ship::Context::LocateFileAcrossAppDirs("archipelia/options.json");
    std::error_code ec;
    if (!schema.empty() && std::filesystem::exists(schema, ec)) {
        return std::filesystem::path(schema).parent_path();
    }
    return std::filesystem::path(Ship::Context::GetPathRelativeToAppDirectory("archipelia"));
}

ClientInfo BuildClientInfo(bool signedBuild) {
    ClientInfo info;
    info.id = signedBuild ? kClientId : kClientIdUnsigned;
    info.name = signedBuild ? kClientName : std::string(kClientName) + " (unsigned apworld)";
    info.version = std::to_string(gBuildVersionMajor) + "." + std::to_string(gBuildVersionMinor) + "." +
                   std::to_string(gBuildVersionPatch);
    info.build = std::string(reinterpret_cast<const char*>(gGitCommitHash)).substr(0, 12);
    info.os = PlatformOs();
    info.arch = PlatformArch();
    return info;
}

// lobby.started room -> the uri the Archipelago client takes ("host:port" tries wss, then ws).
std::string RoomUri(const StartedRoom& room, bool loopbackLobby) {
    const std::string& address = loopbackLobby && !room.localAddress.empty() ? room.localAddress : room.address;
    switch (room.tls) {
        case RoomTls::Yes:
            return "wss://" + address;
        case RoomTls::No:
            return "ws://" + address;
        case RoomTls::Auto:
        default:
            return address;
    }
}

void HandOff(const StartedRoom& room) {
    const std::string uri = RoomUri(room, sClient.LoopbackLobby());
    ApClient& ap = ApClient::GetInstance();
    const bool same = sHandedOff && uri == sHandedUri && room.slotName == sHandedSlot &&
                      ap.GetState() != ApState::Disconnected && ap.GetState() != ApState::Failed;
    if (same) {
        return;
    }
    SPDLOG_INFO("[Archipelia] Lobby started, connecting to the room at {}", uri);
    sHandedOff = true;
    sHandedUri = uri;
    sHandedSlot = room.slotName;
    if (!ap.Connect(uri, room.slotName, room.password)) {
        sError = ap.GetError();
    }
}

std::string sSeatCode; // SeatKey of the running session
bool sHadSeat = false; // this session resumed a saved seat, or was welcomed and saved one

// Keeps the saved seat equal to the lobby's: written after welcome, deleted when the token died or we left.
void SyncSeat() {
    const std::string token = sClient.Token();
    if (!token.empty()) {
        Seat::Save(token, sClient.View().memberId, sAddress, sSeatCode);
        sHadSeat = true;
    } else if (sClient.ForgetToken()) {
        Seat::Forget();
    }
}

// ---- Resume edge cases (README "The member token and the resume path") ------------------------------------------
// The state machine follows the protocol: a dead token ends the session (Failed) and is dropped. What the player
// sees, and the fresh join after resume-invalid, are decided here.

JoinRequest sLast;
std::vector<std::string> sNotices;
int sFreshRejoins = 0; // fresh joins started after resume-invalid, since the last time a lobby got to Ready
bool sFailureHandled = false;

void Notice(const std::string& text) {
    if (sNotices.size() >= 8) {
        sNotices.erase(sNotices.begin());
    }
    sNotices.push_back(text);
}

// Runs once per failed session. resume-invalid (the server restarted, or forgot us): the token is already dropped;
// join again as a new member, once the room is not running. lobby-not-found / lobby-closed / refused after a seat was
// held: the lobby is gone or the host removed us, the seat is cleared and the player is told.
void HandleFailedSession(const LobbyView& view) {
    if (view.phase != LobbyPhase::Failed || !view.failure || sFailureHandled) {
        return;
    }
    sFailureHandled = true;
    const std::string& code = view.failure->code;
    if (code == "resume-invalid") {
        if (sHandedOff) {
            Notice("Your saved seat is cleared. The room connection stays open.");
        } else if (sFreshRejoins >= 3) {
            Notice("Your saved seat is cleared. Joining again did not hold: press Join lobby to try once more.");
        } else {
            sFreshRejoins++;
            Notice("Your saved seat is cleared (the lobby server probably restarted). Joining again as a new member.");
            const JoinRequest again = sLast;
            if (!Start(again)) {
                Notice("Could not join again: " + sError);
            }
        }
    } else if (sHadSeat && (code == "lobby-not-found" || code == "lobby-closed")) {
        Notice("Your saved seat is cleared: this lobby code is closed or no longer exists on this server. Ask the host "
               "for the current code.");
    } else if (sHadSeat && code == "refused") {
        Notice("Your saved seat is cleared: the host removed you from this lobby.");
    }
}

bool sRejoining = false; // HandleFailedSession is starting a fresh join

Status RoomStatus() {
    switch (ApClient::GetInstance().GetState()) {
        case ApState::SlotConnected:
        case ApState::Ready:
            return Status::Connected;
        case ApState::Failed:
            return Status::Failed;
        default:
            return Status::Connecting;
    }
}

void RegisterLobbyPump() {
    COND_HOOK(OnGameFrameUpdate, true, []() { Poll(); });
}

RegisterShipInitFunc sRegisterLobbyPump(RegisterLobbyPump);

} // namespace

// What a saved seat is filed under: the normalized lobby code, or "token:" and the start of the join token (the seat is
// bound to this lobby, and the whole token, which can join the lobby, is not written to the config for it).
// Empty when the reference is neither a code nor a join token.
static std::string SeatKey(const LobbyRef& lobby) {
    if (lobby.ByToken()) {
        return IsJoinToken(lobby.joinToken) ? "token:" + lobby.joinToken.substr(0, 12) : std::string();
    }
    return NormalizeLobbyCode(lobby.code).value_or(std::string());
}

bool Start(const std::string& address, const std::string& code, const std::string& slot, const std::string& yaml,
           const std::string& displayName) {
    JoinRequest request;
    request.address = address;
    request.lobby.code = code;
    request.slot = slot;
    request.yaml = yaml;
    request.displayName = displayName;
    return Start(request);
}

bool Start(const JoinRequest& request) {
    const std::string& address = request.address;
    const std::string& slot = request.slot;
    const std::string& yaml = request.yaml;
    sError.clear();
    sHandedOff = false;
    sHandedUri.clear();
    sHandedSlot.clear();
    sStarted = false;
    sFailureHandled = false;
    if (!sRejoining) {
        sFreshRejoins = 0;
    }
    sRejoining = false;
    sLast = request;

    LobbyRef lobby = request.lobby;
    if (lobby.ByToken()) {
        if (!IsJoinToken(lobby.joinToken)) {
            sError = "That is not a join token. Pick the lobby again in the list, or use its code.";
            return false;
        }
        lobby.code.clear();
    } else {
        const std::optional<std::string> normalized = NormalizeLobbyCode(lobby.code);
        if (!normalized) {
            sError = "That is not a lobby code. A code has 8 letters and digits, like K7QM-4XT2.";
            return false;
        }
        lobby.code = *normalized;
    }
    const std::string seatKey = SeatKey(lobby);
    if (slot.empty() || yaml.empty() || address.empty()) {
        sError = "The server address, the slot name and the player YAML are required.";
        return false;
    }

    const LoadedWorld world = LoadBundledWorld(ArchipeliaDir(), kClientArchipelagoVersion);
    if (!world.found) {
        sError = world.error;
        return false;
    }
    if (world.entry.game != kApGameName) {
        sError = "The bundled apworld is for " + world.entry.game + ", not " + kApGameName + ".";
        return false;
    }

    auto plan = std::make_shared<HelloData>();
    plan->lobbyCode = lobby.code;
    plan->joinToken = lobby.joinToken;
    plan->seat = request.seat;
    plan->client = BuildClientInfo(world.hasProof);
    plan->displayName = request.displayName.empty() ? slot : request.displayName;
    plan->archipelagoVersion = kClientArchipelagoVersion;
    plan->capabilities = { "slots.yaml", "worlds.upload" };
    plan->worlds.push_back(world.entry);
    const UploadFile yamlFile = MakeUploadFile(UploadKind::Yaml, yaml);
    plan->slots.push_back({ slot, kApGameName, yamlFile.sha256, yamlFile.size });
    const std::string problem = ValidateHello(*plan);
    if (!problem.empty()) {
        sError = problem;
        return false;
    }

    LobbyClient::Config config;
    config.address = address;
    config.plan = plan;
    config.files = { world.file, yamlFile };
    config.preflight = true;
    const std::string cert = Ship::Context::LocateFileAcrossAppDirs("networking/cacert.pem");
    std::error_code ec;
    if (!cert.empty() && std::filesystem::exists(cert, ec)) {
        config.caFile = cert;
    }
    // A saved seat for this very lobby is resumed (hello.resume): no lobby.info, no new member.
    const Seat::SavedSeat seat = Seat::Matching(address, seatKey);
    config.resumeToken = seat.token;
    config.resumeMemberId = seat.memberId;
    sSeatCode = seatKey;
    sHadSeat = !seat.token.empty();
    Seat::Remember(seat.token, seat.memberId);
    const auto pin = sPins.find(address);
    if (pin != sPins.end()) {
        config.pinnedFingerprint = pin->second;
    }
    if (!world.hasProof) {
        SPDLOG_WARN("[Archipelia] No Sigstore bundle next to the apworld: joining as an unlisted client");
    }
    sClient.Start(std::move(config));
    sStarted = true;
    sAddress = address; // its fingerprint is remembered once the TLS connection is up (Poll)
    return true;
}

JoinTarget CurrentTarget() {
    return { sLast.address, sLast.lobby };
}

void Leave(bool keepRoom) {
    if (sStarted) {
        sClient.Leave();
    }
    sStarted = false;
    sError.clear();
    sNotices.clear();
    Seat::Forget(); // leaving ends the membership, with or without a running session
    if (keepRoom && sHandedOff) {
        return; // the room runs on its own: the Archipelago connection stays until DisconnectRoom
    }
    DisconnectRoom();
}

bool HasRoom() {
    return sHandedOff && ApClient::GetInstance().GetState() != ApState::Disconnected &&
           ApClient::GetInstance().GetState() != ApState::Failed;
}

void DisconnectRoom() {
    if (sHandedOff) {
        ApClient::GetInstance().Disconnect();
    }
    sHandedOff = false;
    sHandedUri.clear();
    sHandedSlot.clear();
}

std::vector<std::string> TakeNotices() {
    std::vector<std::string> out;
    out.swap(sNotices);
    return out;
}

bool HasSavedSeat(const std::string& address, const LobbyRef& lobby) {
    const std::string key = SeatKey(lobby);
    return !key.empty() && !Seat::Matching(address, key).token.empty();
}

bool HasSavedSeat(const std::string& address, const std::string& code) {
    return HasSavedSeat(address, LobbyRef{ code, std::string() });
}

void Poll() {
    if (!sStarted) {
        return;
    }
    sClient.Pump();
    SyncSeat();
    const LobbyView view = sClient.View();
    if (view.phase == LobbyPhase::Ready || view.phase == LobbyPhase::Started) {
        sFreshRejoins = 0;
    }
    if (view.phase == LobbyPhase::Failed) {
        sRejoining = true; // read by Start when HandleFailedSession joins again
        HandleFailedSession(view);
        sRejoining = false;
    }
    if (!sStarted) {
        return; // the session was replaced by a failed fresh join
    }
    while (const std::optional<StartedRoom> room = sClient.TakeRoom()) {
        HandOff(*room);
    }
    std::string& pin = sPins[sAddress];
    if (pin.empty()) {
        pin = sClient.Fingerprint();
    }
}

LobbyView State() {
    Poll();
    return sClient.View();
}

std::string LastError() {
    if (!sError.empty()) {
        return sError;
    }
    const LobbyView view = State();
    if (view.failure) {
        return LobbyErrorText(*view.failure);
    }
    // The room phase: why the Archipelago client gave up, when it did.
    return sHandedOff ? ApClient::GetInstance().GetError() : std::string();
}

Status GetStatus() {
    if (!sStarted) {
        if (sHandedOff && HasRoom()) {
            return RoomStatus(); // left the lobby, the room connection stays
        }
        return sError.empty() ? Status::Disconnected : Status::Failed;
    }
    const LobbyView view = State();
    switch (view.phase) {
        case LobbyPhase::Idle:
            return Status::Disconnected;
        case LobbyPhase::Failed:
            return Status::Failed;
        case LobbyPhase::Started:
            break;
        default:
            return Status::Connecting;
    }
    if (!sError.empty()) {
        return Status::Failed;
    }
    return RoomStatus();
}

} // namespace Archipelia::Lobby::LobbyMode
