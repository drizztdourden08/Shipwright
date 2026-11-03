#include "LobbyMode.h"

#include <filesystem>
#include <map>
#include <memory>

#include <ship/Context.h>
#include <spdlog/spdlog.h>

#include "LobbyClient.h"
#include "LobbyUploads.h"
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

void RegisterLobbyPump() {
    COND_HOOK(OnGameFrameUpdate, true, []() { Poll(); });
}

RegisterShipInitFunc sRegisterLobbyPump(RegisterLobbyPump);

} // namespace

bool Start(const std::string& address, const std::string& code, const std::string& slot, const std::string& yaml) {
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

    const LoadedWorld world = LoadBundledWorld(ArchipeliaDir());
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
    plan->displayName = slot;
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
}

void Poll() {
    if (!sStarted) {
        return;
    }
    sClient.Pump();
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
