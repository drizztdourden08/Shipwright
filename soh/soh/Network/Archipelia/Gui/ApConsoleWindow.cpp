#include "ApConsoleWindow.h"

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

// Draws the coloured nodes of one console line as a single word-wrapped paragraph. A node can start in the middle of
// a line, so a plain TextWrapped per node would not work; each run is placed with SameLine(0, 0) instead.
static void DrawLine(const ApConsoleLine& line) {
    const float avail = ImGui::GetContentRegionAvail().x;
    ImFont* font = ImGui::GetFont();
    const float scale = ImGui::GetFontSize() / font->FontSize;
    float x = 0.0f;
    bool lineStart = true;

    for (const ApTextNode& node : line.nodes) {
        const char* p = node.text.c_str();
        const char* end = p + node.text.size();
        ImGui::PushStyleColor(ImGuiCol_Text, ColorOf(node.color));
        while (p < end) {
            if (lineStart) {
                while (p < end && *p == ' ') {
                    p++;
                }
                if (p >= end) {
                    break;
                }
            }
            const char* runEnd = font->CalcWordWrapPositionA(scale, p, end, avail - x);
            if (runEnd <= p) {
                if (!lineStart) {
                    lineStart = true;
                    x = 0.0f;
                    continue;
                }
                runEnd = p + 1; // a single word wider than the window: break it anywhere
                while (runEnd < end && (static_cast<unsigned char>(*runEnd) & 0xC0) == 0x80) {
                    runEnd++;
                }
            }
            if (!lineStart) {
                ImGui::SameLine(0.0f, 0.0f);
            }
            ImGui::TextUnformatted(p, runEnd);
            x += ImGui::CalcTextSize(p, runEnd).x;
            lineStart = false;
            p = runEnd;
            if (p < end) { // the rest goes to the next line
                lineStart = true;
                x = 0.0f;
            }
        }
        ImGui::PopStyleColor();
    }
    if (line.nodes.empty()) {
        ImGui::NewLine();
    }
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

void ApConsoleWindow::DrawElement() {
    const float footer = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
    if (ImGui::BeginChild("##ApConsoleLines", ImVec2(0, -footer), true, ImGuiWindowFlags_HorizontalScrollbar)) {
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
    sWindow = std::make_shared<ApConsoleWindow>(CVAR_AP_WINDOW_CONSOLE, "Archipelia Console", ImVec2(620, 360));
    Ship::Context::GetRawInstance()->GetWindow()->GetGui()->AddGuiWindow(sWindow);
}

static RegisterShipInitFunc sRegisterApConsoleWindow(RegisterApConsoleWindow);

} // namespace Archipelia
