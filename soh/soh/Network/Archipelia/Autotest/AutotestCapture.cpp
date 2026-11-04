// Archipelia autotest: the "capture" command (docs/archipelia/AUTOTEST.md, "Captures").
//
// {"cmd": "capture", "page": "options|lobby|server|console|hints", "path": "C:/.../options.png",
//  "lobbyConnect": "auto|manual"}   (optional, menu pages: the connection draft, on Local; restored afterwards)
//
// Flow, one request at a time, driven by TickCapture on the game thread:
//   show    options / lobby / server: the F1 menu on the Archipelia page (the CVars SohGui::ShowRandomizerSettingsMenu
//           uses: gSettings.Menu.ActiveHeader and the section's sidebar CVar). It is one page with two rows (the
//           configuration panel and the container; the collapsible Archipelago options), so the three names show the
//           same page; the first row draws the lobby parts in lobby mode and the server parts in server mode
//           (switching the mode would disconnect, so the page shows the run's mode; the result says which in
//           "panel"). "options" also opens the Archipelago options row and scrolls it into view (the CVar goes back
//           afterwards). console / hints: the Archipelia Console or Hints window, menu closed.
//   settle  at least kSettleFrames game frames and kSettleTime, so ImGui has laid out and sized the windows. With
//           "lobbyConnect": "auto" also until the lobby list has an answer (at most kBrowseWait).
//   grab    the capture GuiWindow queues the frame grab in the next ImGui frame (AutotestCaptureGpu.cpp).
//   write   the grab is written as an RGB PNG (zlib, which SoH links already), then everything this command opened is
//           closed again and the menu returns to the header and section it had.
// Each finished request adds {page, path, ok, panel, width, height, error} to "captures" in the result.
#include "Autotest.h"

#include <chrono>
#include <deque>

#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>
#include <ship/window/gui/Gui.h>
#include <ship/window/gui/GuiWindow.h>
#include <spdlog/spdlog.h>
#include <zlib.h>

#include "soh/Network/Archipelia/ArchipeliaService.h"
#include "soh/Network/Archipelia/Gui/ApConsoleWindow.h"
#include "soh/Network/Archipelia/Gui/ApHintWindow.h"
#include "soh/Network/Archipelia/Gui/OptionsPanel.h"
#include "soh/Network/Archipelia/Lobby/LobbyBrowser.h"
#include "soh/Network/Archipelia/Lobby/LobbyCVars.h"
#include "soh/Network/Archipelia/Options/OptionsCVars.h"
#include "soh/SohGui/SohGui.hpp"
#include "soh/cvar_prefixes.h"

namespace Archipelia::Autotest {

namespace {

using Clock = std::chrono::steady_clock;

constexpr int kSettleFrames = 10;
constexpr std::chrono::milliseconds kSettleTime{ 1500 };
constexpr std::chrono::seconds kGrabTimeout{ 10 };
constexpr std::chrono::seconds kBrowseWait{ 10 };
constexpr int kUnset = -1; // a Connect draft CVar that had no value
constexpr const char* kHeaderCVar = CVAR_SETTING("Menu.ActiveHeader");
constexpr const char* kSidebarCVar = CVAR_SETTING("Menu.ArchipeliaSidebarSection"); // ArchipeliaMenu.cpp

struct Request {
    std::string page;
    std::filesystem::path path;
    std::string lobbyConnect; // "", "auto" or "manual": put the connection draft on Local + this before the page shows
};

enum class Phase { Idle, Settling, Grabbing };

std::deque<Request> sQueue;
Request sCurrent;
Phase sPhase = Phase::Idle;
int sFrames = 0;
Clock::time_point sPhaseStart;
bool sGrabWanted = false; // read by the capture GuiWindow in the next ImGui frame
Json sCaptures = Json::array();

// What the page change replaced, restored after the grab.
struct Saved {
    std::string header;
    std::string sidebar;
    bool menu = false;
    bool console = false;
    bool hints = false;
    bool draft = false; // the connection draft was changed (lobbyConnect)
    int connectMode = kUnset;
    int location = kUnset;
    bool optionsRow = false; // the Archipelago options row was opened for the "options" page
    int optionsOpen = kUnset;
} sSaved;

bool IsPage(const std::string& page) {
    return page == "options" || page == "lobby" || page == "server" || page == "console" || page == "hints";
}

std::string PanelName() {
    return ArchipeliaService::GetInstance().GetMode() == ConnectionMode::Server ? "server" : "lobby";
}

void SetShown(const std::shared_ptr<Ship::GuiWindow>& window, bool shown) {
    if (window == nullptr) {
        return;
    }
    if (shown) {
        window->Show();
    } else {
        window->Hide();
    }
}

void ShowPage(const std::string& page) {
    auto menu = SohGui::GetSohMenu();
    auto console = GetApConsoleWindow();
    auto hints = GetApHintWindow();
    sSaved.header = CVarGetString(kHeaderCVar, "");
    sSaved.sidebar = CVarGetString(kSidebarCVar, "");
    sSaved.menu = menu != nullptr && menu->IsVisible();
    sSaved.console = console != nullptr && console->IsVisible();
    sSaved.hints = hints != nullptr && hints->IsVisible();

    const bool menuPage = page == "options" || page == "lobby" || page == "server";
    sSaved.draft = false;
    if (menuPage && !sCurrent.lobbyConnect.empty()) {
        // the Auto list or the Manual fields as a player sees them on Local; the CVars go back afterwards
        sSaved.draft = true;
        sSaved.connectMode = CVarGetInteger(CVAR_LOBBY_CONNECT_MODE, kUnset);
        sSaved.location = CVarGetInteger(CVAR_LOBBY_LOCATION, kUnset);
        CVarSetInteger(CVAR_LOBBY_LOCATION, 0); // Local
        CVarSetInteger(CVAR_LOBBY_CONNECT_MODE, sCurrent.lobbyConnect == "manual" ? 1 : 0);
    }
    sSaved.optionsRow = page == "options";
    if (sSaved.optionsRow) {
        // the Archipelago options row is collapsed by default: open it and bring it into view for the grab
        sSaved.optionsOpen = CVarGetInteger(CVAR_ARCHIPELIA_OPTIONS_OPEN, kUnset);
        CVarSetInteger(CVAR_ARCHIPELIA_OPTIONS_OPEN, 1);
        ScrollToOptionsSection();
    }
    if (menuPage) {
        CVarSetString(kHeaderCVar, "Archipelia");
        CVarSetString(kSidebarCVar, "Archipelia"); // the one page of the header
    }
    if (menu != nullptr) {
        if (menuPage) {
            menu->Show();
        } else {
            menu->Hide();
        }
    }
    SetShown(console, page == "console");
    SetShown(hints, page == "hints");
}

// An empty value would make the menu look up a header named "" (Menu::DrawElement), so unset ones are cleared.
void RestoreString(const char* name, const std::string& value) {
    if (value.empty()) {
        CVarClear(name);
    } else {
        CVarSetString(name, value.c_str());
    }
}

void RestoreInteger(const char* name, int value) {
    if (value == kUnset) {
        CVarClear(name);
    } else {
        CVarSetInteger(name, value);
    }
}

void RestorePage() {
    if (sSaved.draft) {
        RestoreInteger(CVAR_LOBBY_CONNECT_MODE, sSaved.connectMode);
        RestoreInteger(CVAR_LOBBY_LOCATION, sSaved.location);
        sSaved.draft = false;
    }
    if (sSaved.optionsRow) {
        RestoreInteger(CVAR_ARCHIPELIA_OPTIONS_OPEN, sSaved.optionsOpen);
        sSaved.optionsRow = false;
    }
    RestoreString(kHeaderCVar, sSaved.header);
    RestoreString(kSidebarCVar, sSaved.sidebar);
    auto menu = SohGui::GetSohMenu();
    if (menu != nullptr) {
        if (sSaved.menu) {
            menu->Show();
        } else {
            menu->Hide();
        }
    }
    SetShown(GetApConsoleWindow(), sSaved.console);
    SetShown(GetApHintWindow(), sSaved.hints);
}

// ---- PNG --------------------------------------------------------------------------------------------------------------

void PutBe32(std::string& out, uint32_t value) {
    out.push_back(static_cast<char>((value >> 24) & 0xFF));
    out.push_back(static_cast<char>((value >> 16) & 0xFF));
    out.push_back(static_cast<char>((value >> 8) & 0xFF));
    out.push_back(static_cast<char>(value & 0xFF));
}

void PutChunk(std::string& out, const char* type, const std::string& data) {
    PutBe32(out, static_cast<uint32_t>(data.size()));
    const size_t start = out.size();
    out.append(type, 4);
    out.append(data);
    const uLong crc = crc32(0L, reinterpret_cast<const Bytef*>(out.data() + start), static_cast<uInt>(out.size() - start));
    PutBe32(out, static_cast<uint32_t>(crc));
}

// RGB, 8 bits per channel, filter 0 on every row.
bool EncodePng(const FrameGrab& grab, std::string* png, std::string* error) {
    const size_t stride = static_cast<size_t>(grab.width) * 3;
    std::string raw;
    raw.reserve((stride + 1) * grab.height);
    for (int y = 0; y < grab.height; y++) {
        raw.push_back('\0');
        raw.append(reinterpret_cast<const char*>(grab.rgb.data() + y * stride), stride);
    }
    uLongf packedSize = compressBound(static_cast<uLong>(raw.size()));
    std::string packed(packedSize, '\0');
    const int status = compress2(reinterpret_cast<Bytef*>(packed.data()), &packedSize,
                                 reinterpret_cast<const Bytef*>(raw.data()), static_cast<uLong>(raw.size()), 6);
    if (status != Z_OK) {
        *error = "zlib compress2 failed (" + std::to_string(status) + ")";
        return false;
    }
    packed.resize(packedSize);

    std::string header;
    PutBe32(header, static_cast<uint32_t>(grab.width));
    PutBe32(header, static_cast<uint32_t>(grab.height));
    header.push_back(8); // bit depth
    header.push_back(2); // colour type: RGB
    header.push_back(0); // compression
    header.push_back(0); // filter method
    header.push_back(0); // no interlace

    png->assign("\x89PNG\r\n\x1a\n", 8);
    PutChunk(*png, "IHDR", header);
    PutChunk(*png, "IDAT", packed);
    PutChunk(*png, "IEND", std::string());
    return true;
}

// True once the Auto list has something to show: a lobby listed, or a server that failed (nothing more will come).
bool BrowseAnswered() {
    for (const Lobby::ServerListing& listing : Lobby::LobbyBrowser::Instance().Listings()) {
        if ((listing.state == Lobby::ServerListing::State::Ok && !listing.lobbies.empty()) ||
            listing.state == Lobby::ServerListing::State::Failed) {
            return true;
        }
    }
    return false;
}

// ---- Flow -------------------------------------------------------------------------------------------------------------

void Record(bool ok, const FrameGrab& grab, const std::string& error) {
    Json entry = Json::object();
    entry["page"] = sCurrent.page;
    entry["path"] = PathText(sCurrent.path);
    if (!sCurrent.lobbyConnect.empty()) {
        entry["lobbyConnect"] = sCurrent.lobbyConnect;
    }
    entry["ok"] = ok;
    entry["panel"] = sCurrent.page == "console" || sCurrent.page == "hints" ? Json(nullptr) : Json(PanelName());
    entry["width"] = grab.width;
    entry["height"] = grab.height;
    entry["error"] = error.empty() ? Json(nullptr) : Json(error);
    sCaptures.push_back(entry);
    if (ok) {
        SPDLOG_INFO("[Archipelia] autotest: captured {} ({}x{}) to {}", sCurrent.page, grab.width, grab.height,
                    PathText(sCurrent.path));
    } else {
        SPDLOG_WARN("[Archipelia] autotest: capture of {} failed: {}", sCurrent.page, error);
    }
}

void Complete(const FrameGrab& grab) {
    std::string error = grab.error;
    if (error.empty()) {
        std::string png;
        if (EncodePng(grab, &png, &error)) {
            std::error_code ec;
            std::filesystem::create_directories(sCurrent.path.parent_path(), ec);
            if (!WriteFileAtomic(sCurrent.path, png)) {
                error = "cannot write " + PathText(sCurrent.path);
            }
        }
    }
    Record(error.empty(), grab, error);
    RestorePage();
    sPhase = Phase::Idle;
}

// Never visible as a window: Draw only queues the frame grab into the ImGui frame being built when one is wanted.
class CaptureHook final : public Ship::GuiWindow {
  public:
    using GuiWindow::GuiWindow;

    void Draw() override {
        if (sGrabWanted) {
            sGrabWanted = false;
            QueueFrameGrab();
        }
    }

  protected:
    void InitElement() override {
    }
    void UpdateElement() override {
    }
    void DrawElement() override {
    }
};

std::shared_ptr<CaptureHook> sHook;

} // namespace

bool HandleCapture(const Json& command) {
    const std::string page = command.value("page", std::string());
    const std::string path = command.value("path", std::string());
    const std::string lobbyConnect = command.value("lobbyConnect", std::string());
    if (!IsPage(page) || path.empty() || (!lobbyConnect.empty() && lobbyConnect != "auto" && lobbyConnect != "manual")) {
        SPDLOG_WARN("[Archipelia] autotest: capture needs page (options|lobby|server|console|hints), path and an optional lobbyConnect (auto|manual), got {}",
                    command.dump());
        return false;
    }
    sQueue.push_back(Request{ page, Utf8Path(path), lobbyConnect });
    return true;
}

void InstallCapture() {
    if (sHook != nullptr) {
        return;
    }
    // No visibility CVar: nothing to save, and it is always "visible" so Gui::DrawMenu calls Draw every frame.
    sHook = std::make_shared<CaptureHook>("", true, "Archipelia Autotest Capture");
    Ship::Context::GetRawInstance()->GetWindow()->GetGui()->AddGuiWindow(sHook);
}

void TickCapture() {
    const Clock::time_point now = Clock::now();
    switch (sPhase) {
        case Phase::Idle:
            if (sQueue.empty()) {
                return;
            }
            sCurrent = sQueue.front();
            sQueue.pop_front();
            if (sHook == nullptr) {
                FrameGrab none;
                Record(false, none, "the capture hook is not installed");
                return;
            }
            ShowPage(sCurrent.page);
            sPhase = Phase::Settling;
            sFrames = 0;
            sPhaseStart = now;
            return;
        case Phase::Settling:
            if (++sFrames < kSettleFrames || now - sPhaseStart < kSettleTime) {
                return;
            }
            if (sCurrent.lobbyConnect == "auto" && now - sPhaseStart < kBrowseWait && !BrowseAnswered()) {
                return; // the list is filled by a browse that is still on its way
            }
            {
                FrameGrab stale; // drop a grab left from an earlier request that timed out
                TakeFrameGrab(&stale);
            }
            sGrabWanted = true;
            sPhase = Phase::Grabbing;
            sPhaseStart = now;
            return;
        case Phase::Grabbing: {
            FrameGrab grab;
            if (TakeFrameGrab(&grab)) {
                Complete(grab);
            } else if (now - sPhaseStart > kGrabTimeout) {
                sGrabWanted = false;
                grab.error = "no frame was rendered within 10 s";
                Complete(grab);
            }
            return;
        }
    }
}

Json CaptureResult() {
    Json result = Json::object();
    result["captures"] = sCaptures;
    return result;
}

} // namespace Archipelia::Autotest
