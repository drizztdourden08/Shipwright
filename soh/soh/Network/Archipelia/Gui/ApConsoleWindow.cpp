#include "ApConsoleWindow.h"

#include <algorithm>
#include <string>
#include <vector>

#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>
#include <ship/window/gui/Gui.h>

#include "soh/Network/Archipelia/Archipelago/ApClient.h"
#include "soh/Network/Archipelia/Options/ApCVars.h"
#include "soh/ShipInit.hpp"

namespace Archipelia {

static ImVec4 ColorOf(ApTextColor color) {
    switch (color) {
        case ApTextColor::Gray:
            return ImVec4(0.65f, 0.65f, 0.65f, 1.0f);
        case ApTextColor::Red:
            return ImVec4(0.95f, 0.30f, 0.30f, 1.0f);
        case ApTextColor::Green:
            return ImVec4(0.30f, 0.90f, 0.35f, 1.0f);
        case ApTextColor::Yellow:
            return ImVec4(0.95f, 0.90f, 0.35f, 1.0f);
        case ApTextColor::Blue:
            return ImVec4(0.40f, 0.55f, 1.00f, 1.0f);
        case ApTextColor::Magenta:
            return ImVec4(0.95f, 0.45f, 0.95f, 1.0f);
        case ApTextColor::Cyan:
            return ImVec4(0.35f, 0.90f, 0.95f, 1.0f);
        case ApTextColor::Plum:
            return ImVec4(0.87f, 0.63f, 0.87f, 1.0f);
        case ApTextColor::SlateBlue:
            return ImVec4(0.55f, 0.50f, 0.95f, 1.0f);
        case ApTextColor::Salmon:
            return ImVec4(0.98f, 0.50f, 0.45f, 1.0f);
        case ApTextColor::Error:
            return ImVec4(1.00f, 0.35f, 0.35f, 1.0f);
        case ApTextColor::Log:
            return ImVec4(0.75f, 0.75f, 0.75f, 1.0f);
        case ApTextColor::White:
        case ApTextColor::Default:
        default:
            return ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
    }
}

namespace {

struct Piece {
    ImVec4 color;
    std::string text;
};

// A run of characters with no space in it. It can span several coloured nodes (a name followed by "'s" in another
// colour), and it is never broken apart unless it is wider than the whole window.
struct Word {
    std::vector<Piece> pieces;
    float width = 0.0f;
};

std::vector<Word> SplitWords(const ApConsoleLine& line) {
    std::vector<Word> words;
    Word word;
    auto endWord = [&]() {
        if (!word.pieces.empty()) {
            for (const Piece& piece : word.pieces) {
                word.width += ImGui::CalcTextSize(piece.text.c_str()).x;
            }
            words.push_back(std::move(word));
            word = Word();
        }
    };
    for (const ApTextNode& node : line.nodes) {
        const ImVec4 color = ColorOf(node.color);
        std::string run;
        for (const char c : node.text) {
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                if (!run.empty()) {
                    word.pieces.push_back({ color, run });
                    run.clear();
                }
                endWord();
            } else {
                run += c;
            }
        }
        if (!run.empty()) {
            word.pieces.push_back({ color, run });
        }
    }
    endWord();
    return words;
}

} // namespace

// Draws the coloured nodes of one console line as a single paragraph wrapped at word boundaries: words are laid out
// left to right and a word that does not fit moves to the next row whole. Only a word wider than the window is broken,
// at a character.
static void DrawLine(const ApConsoleLine& line) {
    const float avail = std::max(ImGui::GetContentRegionAvail().x, 1.0f);
    const float rowHeight = ImGui::GetTextLineHeight();
    const float spaceWidth = ImGui::CalcTextSize(" ").x;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    float x = 0.0f;
    float y = 0.0f;

    auto put = [&](const ImVec4& color, const char* begin, const char* end) {
        drawList->AddText(ImVec2(origin.x + x, origin.y + y), ImGui::ColorConvertFloat4ToU32(color), begin, end);
    };
    for (const Word& word : SplitWords(line)) {
        if (x > 0.0f && x + spaceWidth + word.width > avail) {
            x = 0.0f;
            y += rowHeight;
        } else if (x > 0.0f) {
            x += spaceWidth;
        }
        if (word.width <= avail) {
            for (const Piece& piece : word.pieces) {
                put(piece.color, piece.text.c_str(), piece.text.c_str() + piece.text.size());
                x += ImGui::CalcTextSize(piece.text.c_str()).x;
            }
            continue;
        }
        for (const Piece& piece : word.pieces) { // too long for any row: break it between characters
            const char* p = piece.text.c_str();
            const char* end = p + piece.text.size();
            while (p < end) {
                const char* next = p + 1;
                while (next < end && (static_cast<unsigned char>(*next) & 0xC0) == 0x80) {
                    next++;
                }
                const float charWidth = ImGui::CalcTextSize(p, next).x;
                if (x > 0.0f && x + charWidth > avail) {
                    x = 0.0f;
                    y += rowHeight;
                }
                put(piece.color, p, next);
                x += charWidth;
                p = next;
            }
        }
    }
    ImGui::Dummy(ImVec2(avail, y + rowHeight));
}

void ApConsoleWindow::DrawLines() {
    ApClient& client = ApClient::GetInstance();
    const bool limit = CVarGetInteger(CVAR_AP_LIMIT_CONSOLE, 0) != 0;

    if (client.GetConsole().empty()) {
        ImGui::TextDisabled("Nothing yet. Type !help to list the server commands, /clear to clear this window.");
    }
    for (const ApConsoleLine& line : client.GetConsole()) {
        if (limit && !line.concernsUs) {
            continue;
        }
        ImGui::PushID(static_cast<int>(line.id & 0x7fffffff));
        DrawLine(line);
        ImGui::PopID();
    }

    const uint64_t serial = client.GetConsoleSerial();
    if (serial != mLastSerial && mStickToBottom) {
        ImGui::SetScrollHereY(1.0f);
    }
    mLastSerial = serial;
    // Content height settles over the first frames after the window appears; keep following, don't judge the scroll yet
    if (mFollowFrames > 0) {
        mFollowFrames--;
        ImGui::SetScrollHereY(1.0f);
        mStickToBottom = true;
        return;
    }
    // Follow the newest line only while the user has not scrolled up
    mStickToBottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 2.0f;
}

void ApConsoleWindow::Submit() {
    std::string text = mInput;
    mInput[0] = '\0';
    mFocusInput = true;
    const size_t first = text.find_first_not_of(" \t");
    if (first == std::string::npos) {
        return;
    }
    text = text.substr(first, text.find_last_not_of(" \t") - first + 1);

    ApClient& client = ApClient::GetInstance();
    if (text == "/clear") {
        client.ClearConsole();
    } else if (!client.IsSlotConnected()) {
        client.AddConsoleMessage("Not connected to a server.", ApTextColor::Error);
    } else {
        client.Say(text); // the server answers !commands (like !help) with print-json lines
    }
    mStickToBottom = true;
}

// First time: the lower left corner, 45% of the width and 30% of the height, which leaves the HUD uncovered. After
// the player has moved or resized it, ImGui's own ini entry wins (the sizes are only used when there is none).
void ApConsoleWindow::Draw() {
    if (!IsVisible()) {
        return;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float margin = 12.0f;
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + margin, viewport->Pos.y + viewport->Size.y - margin),
                            ImGuiCond_FirstUseEver, ImVec2(0.0f, 1.0f));
    ImGui::SetNextWindowSize(ImVec2(std::max(360.0f, viewport->Size.x * 0.45f), std::max(180.0f, viewport->Size.y * 0.30f)),
                             ImGuiCond_FirstUseEver);
    GuiWindow::Draw();
}

void ApConsoleWindow::DrawElement() {
    if (ImGui::IsWindowAppearing()) {
        mFollowFrames = 3; // a hidden capture shows and hides the window; it must open on the newest lines
    }
    const float footer = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
    if (ImGui::BeginChild("##ApConsoleLines", ImVec2(0, -footer), true)) {
        DrawLines();
    }
    ImGui::EndChild();

    const float sendWidth = ImGui::CalcTextSize("Send").x + ImGui::GetStyle().FramePadding.x * 2.0f;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - sendWidth - ImGui::GetStyle().ItemSpacing.x);
    if (mFocusInput) {
        ImGui::SetKeyboardFocusHere();
        mFocusInput = false;
    }
    bool send = ImGui::InputText("##ApConsoleInput", mInput, sizeof(mInput), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    send |= ImGui::Button("Send##ApConsoleSend");
    if (send) {
        Submit();
    }
}

static std::shared_ptr<ApConsoleWindow> sWindow;

std::shared_ptr<Ship::GuiWindow> GetApConsoleWindow() {
    return sWindow;
}

static void RegisterApConsoleWindow() {
    if (sWindow != nullptr) {
        return;
    }
    sWindow = std::make_shared<ApConsoleWindow>(CVAR_AP_WINDOW_CONSOLE, "Archipelia Console", ImVec2(-1, -1));
    Ship::Context::GetRawInstance()->GetWindow()->GetGui()->AddGuiWindow(sWindow);
}

static RegisterShipInitFunc sRegisterApConsoleWindow(RegisterApConsoleWindow);

} // namespace Archipelia
