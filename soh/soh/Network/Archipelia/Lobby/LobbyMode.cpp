#include "LobbyMode.h"

#include <filesystem>
#include <map>
#include <memory>

#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>
#include <ship/window/gui/Gui.h>
#include <spdlog/spdlog.h>

#include "LobbyClient.h"
#include "LobbyUploads.h"
#include "LobbyCVars.h"
#include "WorldProof.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Network/Archipelia/Archipelago/ApClient.h"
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

// The saved seat. The token is bound to the address and lobby code it was issued for, so a changed address or code
// never sends it somewhere else. It is a secret: never logged.
struct Seat {
    std::string token;
    std::string memberId;
    std::string address;
    std::string code;
};

std::string CVarText(const char* name) {
    const char* value = CVarGetString(name, "");
    return value == nullptr ? std::string() : std::string(value);
}

void RequestCVarSave() {
    Ship::Context::GetRawInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
}

Seat LoadSeat() {
    return { CVarText(CVAR_LOBBY_TOKEN), CVarText(CVAR_LOBBY_MEMBER_ID), CVarText(CVAR_LOBBY_SEAT_ADDRESS),
             CVarText(CVAR_LOBBY_SEAT_CODE) };
}

// A usable seat for this address and (normalized) code, else an empty token.
Seat MatchingSeat(const std::string& address, const std::string& normalizedCode) {
    Seat seat = LoadSeat();
    if (seat.token.empty() || seat.address != address || seat.code != normalizedCode) {
        return Seat();
    }
    return seat;
}

std::string sSeatCode;       // normalized code of the running session
std::string sSavedToken;     // what the CVars hold now, to write only on a change
std::string sSavedMemberId;

void SaveSeat(const std::string& token, const std::string& memberId) {
    CVarSetString(CVAR_LOBBY_TOKEN, token.c_str());
    CVarSetString(CVAR_LOBBY_MEMBER_ID, memberId.c_str());
    CVarSetString(CVAR_LOBBY_SEAT_ADDRESS, sAddress.c_str());
    CVarSetString(CVAR_LOBBY_SEAT_CODE, sSeatCode.c_str());
    RequestCVarSave();
    sSavedToken = token;
    sSavedMemberId = memberId;
}

void ForgetSeat() {
    if (!LoadSeat().token.empty() || !sSavedToken.empty()) {
        CVarClear(CVAR_LOBBY_TOKEN);
        CVarClear(CVAR_LOBBY_MEMBER_ID);
        CVarClear(CVAR_LOBBY_SEAT_ADDRESS);
        CVarClear(CVAR_LOBBY_SEAT_CODE);
        RequestCVarSave();
    }
    sSavedToken.clear();
    sSavedMemberId.clear();
}

// Keeps the saved seat equal to the lobby's: written after welcome, deleted when the token died or we left.
void SyncSeat() {
    const std::string token = sClient.Token();
    if (!token.empty()) {
        const std::string memberId = sClient.View().memberId;
        if (token != sSavedToken || memberId != sSavedMemberId) {
            SaveSeat(token, memberId);
        }
    } else if (sClient.ForgetToken() && !sSavedToken.empty()) {
        ForgetSeat();
    }
}

void RegisterLobbyPump() {
    COND_HOOK(OnGameFrameUpdate, true, []() { Poll(); });
}

RegisterShipInitFunc sRegisterLobbyPump(RegisterLobbyPump);

} // namespace

bool Start(const std::string& address, const std::string& code, const std::string& slot, const std::string& yaml,
           const std::string& displayName) {
    sError.clear();
    sHandedOff = false;
    sHandedUri.clear();
    sHandedSlot.clear();
    sStarted = false;

    const std::optional<std::string> normalized = NormalizeLobbyCode(code);
    if (!normalized) {
        sError = "That is not a lobby code. A code has 8 letters and digits, like K7QM-4XT2.";
        return false;
    }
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
    plan->lobbyCode = *normalized;
    plan->client = BuildClientInfo(world.hasProof);
    plan->displayName = displayName.empty() ? slot : displayName;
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
    const Seat seat = MatchingSeat(address, *normalized);
    config.resumeToken = seat.token;
    config.resumeMemberId = seat.memberId;
    sSeatCode = *normalized;
    sSavedToken = seat.token;
    sSavedMemberId = seat.memberId;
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

void Leave() {
    if (sStarted) {
        sClient.Leave();
    }
    if (sHandedOff) {
        ApClient::GetInstance().Disconnect();
    }
    sStarted = false;
    sHandedOff = false;
    sHandedUri.clear();
    sHandedSlot.clear();
    sError.clear();
    ForgetSeat(); // leaving ends the membership, with or without a running session
}

bool HasSavedSeat(const std::string& address, const std::string& code) {
    const std::optional<std::string> normalized = NormalizeLobbyCode(code);
    return normalized && !MatchingSeat(address, *normalized).token.empty();
}

void Poll() {
    if (!sStarted) {
        return;
    }
    sClient.Pump();
    SyncSeat();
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
    return view.failure ? view.failure->message : std::string();
}

Status GetStatus() {
    if (!sStarted) {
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

} // namespace Archipelia::Lobby::LobbyMode
