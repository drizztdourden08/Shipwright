// Archipelia autotest: entry point and driver (docs/archipelia/AUTOTEST.md, "Flow inside SoH").
// RegisterShipInitFunc runs it once at boot; without ARCHIPELIA_AUTOTEST it returns at once and nothing else here runs.
//
// Flow:
//   boot   CVars for this process only: BootSequence = File Select (CustomLogoTitle.cpp skips the logos and the title
//          and goes straight to FileChoose_Init), Volume.Master = 0, DebugEnabled = 0 (no debug save / map select
//          for file 1). First frame: windowed, at most 640x480 (or the config's "window" size, for captures). The CVars
//          are never saved by this code; other code that saves CVars writes them to the harness-owned run folder.
//   join   first frame: importYaml (AutotestImportYaml.cpp), SoH Randomizer preset + values, slot name, then
//          LobbyMode::Start (lobby; with "lobby.auto" a lobby.browse comes first and the first joinable lobby is joined
//          by its join token) or ArchipeliaService Server mode + Connect (server). With "holdJoin" everything up to the
//          start is done, the stage is "holding" and the start waits for the {"cmd": "join"} command (the harness
//          captures the Connect page as the player sees it before joining).
//   file   AutotestFileSelect.cpp, as soon as File Select's main menu is idle and the AP snapshot is ready; with
//          "fileSelect": "human" AutotestFileSelectHuman.cpp instead (Prepare seed, then controller presses only).
//   report every frame the stage is recomputed; the result file is written on every stage change and once per second
//          (ReplaceFile: temp file + replace, retried while the harness holds the file). The command file is polled once per second.
//   capture "capture" command: AutotestCapture.cpp shows an Archipelia page and writes the rendered frame as a PNG.
//   end    "quit" -> stage done; any failure or the timeout -> stage failed. Both write the result, then close the
//          window (the normal exit path, DeinitOTR). Nothing saves the game file on the way out.
#include "Autotest.h"

#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <memory>

#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>
#include <spdlog/spdlog.h>

#include "soh/Enhancements/enhancementTypes.h"
#include "soh/Enhancements/Presets/Presets.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Network/Archipelia/ArchipeliaService.h"
#include "soh/Network/Archipelia/Archipelago/ApClient.h"
#include "soh/Network/Archipelia/Archipelago/ApSave.h"
#include "soh/Network/Archipelia/Gui/OptionsState.h"
#include "soh/Network/Archipelia/Lobby/LobbyCVars.h"
#include "soh/Network/Archipelia/Lobby/LobbyMode.h"
#include "soh/Network/Archipelia/Lobby/LobbyProbe.h"
#include "soh/Network/Archipelia/Options/ApCVars.h"
#include "soh/Network/Archipelia/Options/RandoSettingsBridge.h"
#include "soh/SaveManager.h"
#include "soh/ShipInit.hpp"
#include "soh/cvar_prefixes.h"

namespace Archipelia::Autotest {

namespace {

using Clock = std::chrono::steady_clock;
namespace LobbyMode = Lobby::LobbyMode;

constexpr const char* kEnvVar = "ARCHIPELIA_AUTOTEST";
constexpr uint32_t kMaxWidth = 640;
constexpr uint32_t kMaxHeight = 480;
constexpr int kBadCommandReads = 3; // a command file that does not parse this often in a row is dropped

bool sActive = false;
bool sConfigOk = false;
Config sConfig;

std::string sStage = "booting";
std::string sError;
bool sFinal = false;       // stage is failed or done
bool sDirty = true;        // write the result this frame
bool sFirstFrame = true;
bool sJoinStarted = false;
bool sJoinHeld = false;    // "holdJoin": prepared, waiting for the "join" command
bool sClosing = false;
int sBadCommands = 0;
Clock::time_point sStart;
Clock::time_point sLastTick;

std::filesystem::path ConfigPathFromEnv() {
#ifdef _WIN32
    const wchar_t* value = _wgetenv(L"ARCHIPELIA_AUTOTEST");
    return value == nullptr ? std::filesystem::path() : std::filesystem::path(value);
#else
    const char* value = std::getenv(kEnvVar);
    return value == nullptr ? std::filesystem::path() : Utf8Path(value);
#endif
}

std::string UtcNow() {
    const std::time_t now = std::time(nullptr);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &now);
#else
    gmtime_r(&now, &utc);
#endif
    char text[32];
    std::strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%SZ", &utc);
    return text;
}

void SetStage(const std::string& stage) {
    if (stage != sStage) {
        SPDLOG_INFO("[Archipelia] autotest: stage {} -> {}", sStage, stage);
        sStage = stage;
        sDirty = true;
    }
}

void Finish(const std::string& stage, const std::string& error) {
    if (sFinal) {
        return;
    }
    if (!error.empty()) {
        SPDLOG_ERROR("[Archipelia] autotest failed: {}", error);
    }
    sError = error;
    SetStage(stage);
    sFinal = true;
    sDirty = true;
}

void Fail(const std::string& error) {
    Finish("failed", error);
}

// ---- Boot -----------------------------------------------------------------------------------------------------------

void ApplyBootCVars() {
    CVarSetInteger(CVAR_SETTING("BootSequence"), BOOTSEQUENCE_FILESELECT);
    ShipInit::Init(CVAR_SETTING("BootSequence")); // registers OnZTitleUpdateSkipToFileSelect
    CVarSetInteger(CVAR_SETTING("Volume.Master"), 0);
    ShipInit::Init(CVAR_SETTING("Volume.Master")); // AudioSettings refreshes its cached master volume
    CVarSetInteger(CVAR_DEVELOPER_TOOLS("DebugEnabled"), 0); // read live by Ship_QuestDebugEnabled
    if (sConfig.fileSelect == "human") {
        // the game's own "default name" option: the name entry then starts with "Link" (AutotestFileSelectHuman.cpp)
        CVarSetInteger(CVAR_ENHANCEMENT("LinkDefaultName"), 1);
    }
    if (sConfig.deathLink) {
        // ApClient::Connect reads it for the DeathLink tag; ApGameBridge sends and applies deaths only while it is on
        CVarSetInteger(CVAR_AP_DEATH_LINK, 1);
    }
    if (sConfig.lobbyLocalPort > 0) {
        // the harness's lobby server, when the default port is taken by another Archipelia on this computer
        CVarSetInteger(CVAR_LOBBY_LOCAL_PORT, sConfig.lobbyLocalPort);
    }
}

void ShrinkWindow() {
    auto window = Ship::Context::GetRawInstance()->GetWindow();
    if (window == nullptr) {
        return;
    }
    if (window->IsFullscreen()) {
        window->SetFullscreen(false);
    }
    if (sConfig.windowWidth > 0 && sConfig.windowHeight > 0) {
        // asked for (captures): the menu needs room to lay out like on a player's screen
        window->SetCurrentDimensions(static_cast<uint32_t>(sConfig.windowWidth),
                                     static_cast<uint32_t>(sConfig.windowHeight));
    } else if (window->GetWidth() > kMaxWidth || window->GetHeight() > kMaxHeight) {
        window->SetCurrentDimensions(kMaxWidth, kMaxHeight);
    }
}

// ---- Join -----------------------------------------------------------------------------------------------------------

std::string sYaml;                           // the player YAML of the lobby join
std::unique_ptr<Lobby::LobbyProbe> sBrowse;  // the browse of "lobby.auto", until it answers
void StartLobbyJoin(LobbyMode::JoinRequest request);
void StartJoin();

// The config's "options.values": rows the Randomizer tab feeds are set through the tab (WriteToRandomizer, as Import
// YAML does), the Archipelago-only rows on the options page's own values. False (stage failed) on a refused value.
bool ApplyOptionValues(OptionsState& options) {
    OptionValues mapped(options.Schema());
    options.MergedValues(mapped); // start from what the tab holds, so only the named rows change
    bool anyMapped = false;
    for (const auto& entry : sConfig.values.items()) {
        std::string error;
        if (IsRandoFedKey(entry.key())) {
            if (!mapped.Set(entry.key(), entry.value(), &error)) {
                Fail("option " + entry.key() + ": " + error);
                return false;
            }
            anyMapped = true;
        } else if (!options.SetValue(entry.key(), entry.value(), error)) {
            Fail("option " + entry.key() + ": " + error);
            return false;
        }
    }
    if (anyMapped) {
        for (const std::string& note : WriteToRandomizer(mapped, options.Schema())) {
            SPDLOG_INFO("[Archipelia] autotest: {}", note);
        }
    }
    return true;
}

// Everything before the connection: the options, the slot name, the mode. False (stage failed) when one is refused.
bool PrepareJoin() {
    OptionsState& options = OptionsState::Instance();
    options.EnsureLoaded();
    if (!options.Ready()) {
        Fail("the option schema did not load: " + options.LoadError());
        return false;
    }
    std::string message;
    if (!RunImportYaml(sConfig, &message)) { // first: the preset and values below win over the file
        Fail(message);
        return false;
    }
    if (!sConfig.preset.empty()) {
        // A SoH preset (the Presets menu), its Randomizer section only: the game options live in the Randomizer tab.
        if (GetPresetFileContents(sConfig.preset).empty()) {
            Fail("options.preset: no SoH preset named \"" + sConfig.preset + "\"");
            return false;
        }
        applyPreset(sConfig.preset, { PRESET_SECTION_RANDOMIZER });
    }
    if (!ApplyOptionValues(options)) {
        return false;
    }
    const bool server = sConfig.mode == "server";
    if (!(server && sConfig.holdJoin)) { // a held server run keeps the Server fields as a player finds them
        options.SetSlotName(sConfig.slot);
    }

    ArchipeliaService& service = ArchipeliaService::GetInstance();
    if (server) {
        service.SetMode(ConnectionMode::Server);
        return true;
    }
    service.SetMode(ConnectionMode::Lobby);
    const PlayerYamlResult& yaml = options.Preview();
    if (!yaml.ok) {
        Fail("the player YAML is not valid: " + yaml.ErrorText());
        return false;
    }
    sYaml = yaml.text;
    return true;
}

void Join() {
    if (!PrepareJoin()) {
        return;
    }
    if (sConfig.holdJoin) {
        sJoinHeld = true;
        SPDLOG_INFO("[Archipelia] autotest: holding the join until the \"join\" command");
        return;
    }
    StartJoin();
}

// The connection itself: Server mode Connect, or the lobby join (Auto: browse first).
void StartJoin() {
    sJoinHeld = false;
    sJoinStarted = true;
    ArchipeliaService& service = ArchipeliaService::GetInstance();
    if (sConfig.mode == "server") {
        OptionsState::Instance().SetSlotName(sConfig.slot);
        service.SetAddress(sConfig.serverAddress);
        service.SetSlotName(sConfig.slot);
        service.SetPassword(sConfig.serverPassword);
        service.Connect();
        SPDLOG_INFO("[Archipelia] autotest: connecting to {} as {}", sConfig.serverAddress, sConfig.slot);
        return;
    }
    if (sConfig.lobbyAuto) {
        // Auto: ask the server which lobbies it shows (the Lobby page's list), then join the first joinable one.
        const std::string cert = Ship::Context::LocateFileAcrossAppDirs("networking/cacert.pem");
        std::error_code ec;
        sBrowse = Lobby::LobbyProbe::Browse(sConfig.lobbyAddress,
                                            !cert.empty() && std::filesystem::exists(cert, ec) ? cert : std::string());
        SPDLOG_INFO("[Archipelia] autotest: browsing {} for a lobby to join", sConfig.lobbyAddress);
        return;
    }
    LobbyMode::JoinRequest request;
    request.address = sConfig.lobbyAddress;
    request.lobby.code = sConfig.lobbyCode;
    request.lobby.joinToken = sConfig.lobbyJoinToken;
    StartLobbyJoin(request);
}

void StartLobbyJoin(LobbyMode::JoinRequest request) {
    request.slot = sConfig.slot;
    request.yaml = sYaml;
    request.displayName = sConfig.displayName;
    if (!LobbyMode::Start(request)) {
        Fail("the lobby join was refused: " + LobbyMode::LastError());
        return;
    }
    SPDLOG_INFO("[Archipelia] autotest: joining lobby {} on {} as {}",
                request.lobby.ByToken() ? "by join token" : request.lobby.code, request.address, sConfig.slot);
}

// The answer of the Auto browse: the first lobby the server calls joinable, joined by its token.
void TickAutoJoin() {
    if (!sBrowse || sFinal) {
        return;
    }
    const Lobby::ProbeResult result = sBrowse->Result();
    if (result.state == Lobby::ProbeResult::State::Running) {
        return;
    }
    sBrowse.reset();
    if (result.state == Lobby::ProbeResult::State::Failed) {
        Fail("browsing " + sConfig.lobbyAddress + " failed: " + result.failure.code +
             (result.failure.message.empty() ? std::string() : " (" + result.failure.message + ")"));
        return;
    }
    for (const Lobby::BrowsedLobby& lobby : result.answer.browse.lobbies) {
        if (lobby.joinable) {
            LobbyMode::JoinRequest request;
            request.address = sConfig.lobbyAddress;
            request.lobby.joinToken = lobby.joinToken;
            StartLobbyJoin(request);
            return;
        }
    }
    Fail("no joinable lobby on " + sConfig.lobbyAddress);
}


std::string FailureText() {
    if (!FileError().empty()) {
        return FileError();
    }
    const std::string generation = GenerationFailureText(sConfig.mode == "lobby" && sJoinStarted);
    if (!generation.empty()) {
        return generation;
    }
    if (ArchipeliaService::GetInstance().GetStatus() != Status::Failed) {
        return std::string();
    }
    std::string reason = sConfig.mode == "lobby" ? LobbyMode::LastError() : std::string();
    if (reason.empty()) {
        reason = ApClient::GetInstance().GetError();
    }
    return reason.empty() ? std::string("the connection failed") : reason;
}

std::string CurrentStage() {
    if (sStage == "in-game" || (ApSave::IsBound() && GameInteractor::IsSaveLoaded())) {
        return "in-game";
    }
    if (FileCreated()) {
        return "seed-ready";
    }
    if (!sJoinStarted) {
        return sJoinHeld ? "holding" : "booting";
    }
    const ApClient& client = ApClient::GetInstance();
    if (client.IsSlotConnected()) {
        return "connected";
    }
    if (client.GetState() == ApState::Connecting) {
        return "room-connecting";
    }
    if (sConfig.mode != "lobby") {
        return "joining";
    }
    switch (LobbyMode::State().phase) {
        case Lobby::LobbyPhase::Pending:
            return "lobby-pending";
        case Lobby::LobbyPhase::Ready:
            return "lobby-ready";
        case Lobby::LobbyPhase::Started:
            return "room-connecting";
        default:
            return "joining";
    }
}

void UpdateStage() {
    if (sFinal) {
        return;
    }
    const std::string failure = FailureText();
    if (!failure.empty()) {
        Fail(failure);
        return;
    }
    SetStage(CurrentStage());
}

// ---- Files ----------------------------------------------------------------------------------------------------------

void WriteResult() {
    if (sConfig.resultPath.empty()) {
        return;
    }
    Json result = Json::object();
    result["stage"] = sStage;
    const Json body = BuildResult(sConfig); // named: items() of a temporary would dangle
    for (const auto& entry : body.items()) {
        result[entry.key()] = entry.value();
    }
    const Json captures = CaptureResult();
    for (const auto& entry : captures.items()) {
        result[entry.key()] = entry.value();
    }
    result["error"] = sError.empty() ? Json(nullptr) : Json(sError);
    result["time"] = UtcNow();
    // Retries the replace (the harness may hold the file open); on failure it logs, keeps the old file and the next
    // write (at most a second away) tries again.
    WriteFileAtomic(sConfig.resultPath, result.dump(2));
}

void PollCommand() {
    std::error_code ec;
    if (sConfig.commandPath.empty() || !std::filesystem::exists(sConfig.commandPath, ec)) {
        return;
    }
    std::string text;
    if (!ReadTextFile(sConfig.commandPath, &text)) {
        return;
    }
    const Json command = Json::parse(text, nullptr, false);
    if (command.is_discarded() || !command.is_object()) {
        if (++sBadCommands >= kBadCommandReads) {
            SPDLOG_WARN("[Archipelia] autotest: dropping a command file that is not a JSON object");
            sBadCommands = 0;
            std::filesystem::remove(sConfig.commandPath, ec);
        }
        return; // maybe still being written: try again next second
    }
    sBadCommands = 0;
    const std::string name = command.value("cmd", std::string());
    if (name == "quit") {
        SPDLOG_INFO("[Archipelia] autotest: quit requested");
        Finish("done", sError);
    } else if (name == "say") {
        const std::string line = command.value("text", std::string());
        if (!ApClient::GetInstance().Say(line)) {
            SPDLOG_WARN("[Archipelia] autotest: say failed (slot not connected)");
        }
    } else if (name == "join") {
        if (sJoinHeld) {
            StartJoin();
        } else {
            SPDLOG_WARN("[Archipelia] autotest: \"join\" ignored (no join is held)");
        }
    } else if (name == "capture") {
        HandleCapture(command);
    } else if (!HandleAction(name, command)) {
        SPDLOG_WARN("[Archipelia] autotest: unknown command \"{}\"", name);
    }
    std::filesystem::remove(sConfig.commandPath, ec);
}

void CloseGame() {
    sClosing = true;
    SPDLOG_INFO("[Archipelia] autotest: closing ({})", sStage);
    Ship::Context::GetRawInstance()->GetWindow()->Close();
}

// ---- Frame ----------------------------------------------------------------------------------------------------------

void OnFrame() {
    if (sClosing) {
        return;
    }
    const Clock::time_point now = Clock::now();
    if (sFirstFrame) {
        sFirstFrame = false;
        sLastTick = now;
        ShrinkWindow();
        if (sConfigOk) {
            Join();
        }
    }
    TickAutoJoin();
    InstallReceivedTap();
    TickActions();
    TickFileSelect();
    TickCapture();
    UpdateStage();

    const bool tick = now - sLastTick >= std::chrono::seconds(1);
    if (tick) {
        sLastTick = now;
        if (!sFinal) {
            PollCommand();
        }
        if (!sFinal && now - sStart >= std::chrono::seconds(sConfig.timeoutSeconds)) {
            Fail("timeout after " + std::to_string(sConfig.timeoutSeconds) + " s in stage " + sStage);
        }
    }
    if (tick || sDirty) {
        sDirty = false;
        WriteResult();
    }
    if (sFinal) {
        CloseGame();
    }
}

void InitAutotest() {
    const std::filesystem::path configPath = ConfigPathFromEnv();
    if (configPath.empty() || sActive) {
        return;
    }
    sActive = true;
    sStart = Clock::now();
    SPDLOG_INFO("[Archipelia] autotest: {} = {}", kEnvVar, PathText(configPath));

    std::string error;
    sConfigOk = LoadConfig(configPath, &sConfig, &error);
    if (!sConfigOk) {
        // Reported in the result file when resultPath was readable; the first frame then closes the game.
        Fail(error);
    }
    ApplyBootCVars();
    if (sConfigOk) {
        InstallFileSelect(sConfig.saveSlot, sConfig.fileSelect == "human");
    }
    GameInteractor::Instance->RegisterGameHook<GameInteractor::OnGameFrameUpdate>(OnFrame);
    InstallDeathMenuHook();
    InstallCapture();
}

RegisterShipInitFunc sInitFunc(InitAutotest);

} // namespace

} // namespace Archipelia::Autotest
