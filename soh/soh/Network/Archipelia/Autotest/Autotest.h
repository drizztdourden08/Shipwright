#pragma once

// Archipelia autotest: the unattended end-to-end test mode (docs/archipelia/AUTOTEST.md, binding contract).
//
// Active only when the environment variable ARCHIPELIA_AUTOTEST holds the path of a config file. Without it nothing in
// this folder registers a hook or touches a CVar. Internal declarations shared by the Autotest*.cpp files:
//
//   Autotest.cpp            ShipInit entry, boot CVars (title skip, mute, small window), join, stage machine, result
//                           and command timers, timeout, exit
//   AutotestConfig.cpp      config file parsing, file helpers
//   AutotestFileSelect.cpp  new Randomizer file in saveSlot from the built seed, then load it (File Select, direct)
//   AutotestFileSelectHuman.cpp  the same through controller presses only ("fileSelect": "human")
//   AutotestLobbyFailure.cpp  lobby generation failure that the host does not retry
//   AutotestImportYaml.cpp  "importYaml": ParsePlayerYaml on a template file, applied to the Options state
//   AutotestResult.cpp      received-item tap on the AP bridge, watch items, result JSON
//   AutotestActions.cpp     commands that exercise the bridge: check, die, goal; DeathLink tap and death bookkeeping
//   AutotestCapture.cpp     "capture" command: open an Archipelia page, grab the rendered frame, write a PNG
//   AutotestCaptureGpu.cpp  the frame grab itself (ImGui draw callback, DirectX 11 render target read back)
//
// Everything runs on the game thread (OnGameFrameUpdate / OnFileChooseMain), like ApClient and LobbyMode, except the
// frame grab callback, which the ImGui renderer backend runs while it renders the frame.

#ifdef __cplusplus

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace Archipelia::Autotest {

using Json = nlohmann::ordered_json;

struct Config {
    std::string mode = "lobby"; // "lobby" | "server"
    std::string lobbyAddress;
    std::string lobbyCode;           // Manual: the lobby code
    std::string lobbyJoinToken;      // or the join token of a lobby (the Auto list gives one); then no code
    bool lobbyAuto = false;          // Auto: browse lobby.address and join the first joinable lobby on it
    int lobbyLocalPort = 0;          // "lobby.localPort": port the Local list browses (0 = keep the CVar, default 38290)
    std::string displayName;
    std::string serverAddress;
    std::string serverPassword;
    std::string slot;
    std::string preset;              // empty = keep the Randomizer tab as it is; else a SoH preset name, Randomizer section only
    Json values = Json::object();    // option key -> value, applied after the preset: Randomizer-fed rows go to the Randomizer tab
    int saveSlot = 1;                // 1..3, overwritten
    std::filesystem::path resultPath;
    std::filesystem::path commandPath;
    int timeoutSeconds = 600;
    std::vector<std::string> watchItems;
    bool deathLink = false;          // switch the DeathLink option (tag) on before the connection is made
    int windowWidth = 0;             // "window": {"width", "height"}; 0 = at most 640x480 (the default small window)
    int windowHeight = 0;
    std::string fileSelect = "direct"; // "direct" (calls) | "human" (controller presses only)
    std::filesystem::path importYaml;  // player YAML imported into the Options state before the join; empty = none
    bool holdJoin = false;             // do everything up to the join, then wait for {"cmd": "join"} (stage "holding")
};

// ---- AutotestConfig.cpp
// Reads and checks the config. On failure `error` says why and `config` may be partly filled.
bool LoadConfig(const std::filesystem::path& file, Config* config, std::string* error);
// UTF-8 text (as JSON strings are) -> path, without the deprecated u8path.
std::filesystem::path Utf8Path(const std::string& text);
// Path -> UTF-8 text for logs and messages (path::string() can throw on Windows).
std::string PathText(const std::filesystem::path& path);
bool ReadTextFile(const std::filesystem::path& file, std::string* text);
// Writes `text` to `file` through file.temp and a replace, retrying the replace for a fraction of a second (on Windows
// it fails while the harness has the file open). Returns false, after logging, when it gave up; the temp file is gone.
bool WriteFileAtomic(const std::filesystem::path& file, const std::string& text);

// ---- AutotestLobbyFailure.cpp
// Non-empty once a lobby generation failure stayed unanswered for 15 s (lobby mode, join started); the run then fails.
std::string GenerationFailureText(bool lobbyJoined);

// ---- AutotestFileSelect.cpp
// Registers the OnFileChooseMain hook that, once the AP snapshot is ready, builds the seed, creates a Randomizer file
// in `saveSlot` (1..3) and loads it. Call once. `human`: the AutotestFileSelectHuman.cpp path instead (Prepare seed, then
// controller presses only).
void InstallFileSelect(int saveSlot, bool human);
bool FileCreated();             // the file was created (direct: and FileChoose_LoadGame was armed)
const std::string& FileError(); // why building the seed or creating the file failed, empty otherwise
// Every frame (Autotest.cpp OnFrame): the human path checks that the loaded file is bound to the AP seed.
void TickFileSelect();
// {"fileSelectPath", "fileCreated", "questType", and for the human path "fileSelectStages", "fileSelectPresses",
// "apBound"}, merged into the result by BuildResult.
Json FileSelectResult();

// ---- AutotestFileSelectHuman.cpp (called by AutotestFileSelect.cpp)
void InstallHumanFileSelect(int saveSlot);
bool HumanFileCreated();
const std::string& HumanFileError();
void TickHumanFileSelect();
Json HumanFileSelectResult();

// ---- AutotestImportYaml.cpp
// Runs ParsePlayerYaml on config.importYaml against the shipped schema and applies the result to the Options state (the
// Import YAML button's path, OptionsState::ImportYamlText). Called once at the join, before the preset and values.
// Returns false (and sets `error`) when the import is not ok. The outcome goes to the result as "importYaml".
bool RunImportYaml(const Config& config, std::string* error);
// {"importYaml": {ok, applied, skipped: [...], errors: [...]}}, or an empty object when no import was asked for.
Json ImportYamlResult();

// ---- AutotestResult.cpp
// Wraps ApBridgeCallbacks::onItemsReceived to record every item the server sends. Safe to call every frame: it does
// something only while the installed callback is not ours yet.
void InstallReceivedTap();
// The result document of the contract, without "stage", "error" and "time" (Autotest.cpp adds those).
Json BuildResult(const Config& config);

// ---- AutotestActions.cpp
// Commands from the harness that make the bridge do what a player would. `name` is the command ("check", "die",
// "goal"); returns false for any other name. The work is queued and done by TickActions when the game can take it.
bool HandleAction(const std::string& name, const Json& command);
// Every frame (Autotest.cpp OnFrame): puts the DeathLink tap in front of ApGameBridge's callback, runs the queued
// actions, and watches the death state to tell a death we caused from one that came in over DeathLink.
void TickActions();
// Registers the OnGameStateMainStart hook that answers the death menu ("Save?" -> No, "Continue?" -> Yes) by adding an
// A press to controller 0's input for that frame. Call once, only when the autotest is active.
void InstallDeathMenuHook();
// Result fields of the actions (checkCollected, deathKilled, deathReceived, deathApplied, deathSource, dying,
// goalTriggered, actionError), merged into the result by BuildResult.
Json ActionsResult();

// ---- AutotestCapture.cpp
// The "capture" command: shows one Archipelia page ("options", "lobby", "server", "console", "hints"), lets it draw for
// a moment (the lobby page can first be put on its "lobbyConnect": "auto" or "manual" draft, on Local), copies the rendered frame (game and ImGui, as presented) to a PNG at `path`, then hides what it opened.
// Requests are queued and done one at a time by TickCapture. Returns false (and logs) for a malformed command.
bool HandleCapture(const Json& command);
// Registers the GuiWindow that puts the frame grab callback into ImGui's draw data. Call once, only when active.
void InstallCapture();
// Every frame (Autotest.cpp OnFrame).
void TickCapture();
// {"captures": [{page, path, ok, panel, width, height, error}]}, merged into the result by BuildResult.
Json CaptureResult();

// ---- AutotestCaptureGpu.cpp
// The renderer side of the capture: an ImGui draw callback, run by the ImGui renderer backend while it renders the
// main viewport's foreground draw list (the last thing drawn before the frame is presented), that copies the bound
// render target to CPU memory. DirectX 11 only (LUS's default on Windows); other backends report an error.
struct FrameGrab {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgb; // width * height * 3, top row first
    std::string error;        // set instead of pixels when the grab failed
};
// Called inside the ImGui frame (from a GuiWindow::Draw): queues the grab callback on the foreground draw list.
void QueueFrameGrab();
// Game thread: the grab of the frame QueueFrameGrab was called in, once the renderer has run it.
bool TakeFrameGrab(FrameGrab* grab);

} // namespace Archipelia::Autotest

#endif // __cplusplus
