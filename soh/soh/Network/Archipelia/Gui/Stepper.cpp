#include "Stepper.h"

#include <algorithm>

#include "soh/SohGui/SohGui.hpp"
#include "soh/SohGui/UIWidgets.hpp"

namespace Archipelia {

namespace {

constexpr int kMaxSteps = 8;

// Geometry in font sizes, so the stepper follows the menu's scale.
float Radius() {
    return ImGui::GetFontSize() * 0.85f;
}
float PadX() {
    return ImGui::GetFontSize() * 0.5f;
}
float LabelGap() {
    return ImGui::GetFontSize() * 0.7f;
}
float RowHeight() {
    return ImGui::GetFontSize() * 3.0f;
}

} // namespace

float StepperWidth(const char* const* labels, int count) {
    float widest = 0.0f;
    for (int i = 0; i < count; i++) {
        widest = std::max(widest, ImGui::CalcTextSize(labels[i]).x);
    }
    return PadX() * 2.0f + Radius() * 2.0f + LabelGap() + widest;
}

int DrawStepper(const char* id, const char* const* labels, int count, int current, unsigned clickable, bool failed) {
    const int shown = std::min(count, kMaxSteps);
    ImGui::PushID(id);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec4 theme = UIWidgets::ColorValues.at(THEME_COLOR);
    const ImU32 themeCol = ImGui::GetColorU32(theme);
    const ImU32 redCol = ImGui::GetColorU32(ImVec4(0.90f, 0.25f, 0.25f, 1.0f));
    const ImU32 dimCol = ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.28f));
    const ImU32 dimText = ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.45f));
    const ImU32 brightText = ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
    const ImU32 doneText = ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.82f));

    const float width = StepperWidth(labels, count);
    const float rowHeight = RowHeight();
    const float radius = Radius();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    int clicked = -1;
    bool hovered[kMaxSteps] = {};

    // The rows as items first, so hover and click are known before anything is drawn.
    for (int i = 0; i < shown; i++) {
        ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + rowHeight * static_cast<float>(i)));
        ImGui::PushID(i);
        if (((clickable >> i) & 1u) != 0) {
            if (ImGui::InvisibleButton("##step", ImVec2(width, rowHeight))) {
                clicked = i;
            }
            hovered[i] = ImGui::IsItemHovered();
            if (hovered[i]) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            }
        } else {
            ImGui::Dummy(ImVec2(width, rowHeight));
        }
        ImGui::PopID();
    }

    const float centerX = origin.x + PadX() + radius;
    auto centerY = [&](int i) { return origin.y + rowHeight * (static_cast<float>(i) + 0.5f); };

    // Connecting lines under the markers: theme colour up to the current step, dim after it.
    for (int i = 0; i + 1 < shown; i++) {
        draw->AddLine(ImVec2(centerX, centerY(i) + radius), ImVec2(centerX, centerY(i + 1) - radius),
                      i < current ? themeCol : dimCol, 2.0f);
    }

    for (int i = 0; i < shown; i++) {
        const ImVec2 center(centerX, centerY(i));
        if (hovered[i]) {
            draw->AddRectFilled(ImVec2(origin.x, origin.y + rowHeight * static_cast<float>(i) + 2.0f),
                                ImVec2(origin.x + width, origin.y + rowHeight * static_cast<float>(i + 1) - 2.0f),
                                ImGui::GetColorU32(ImVec4(theme.x, theme.y, theme.z, 0.22f)), 6.0f);
        }
        const float textX = center.x + radius + LabelGap();
        const float textY = center.y - ImGui::GetTextLineHeight() * 0.5f;
        if (i < current) {
            draw->AddCircleFilled(center, radius, themeCol, 24);
            // The check mark: a short stroke down, a long one up.
            const float r = radius;
            const ImVec2 points[3] = { ImVec2(center.x - r * 0.42f, center.y + r * 0.02f),
                                       ImVec2(center.x - r * 0.10f, center.y + r * 0.34f),
                                       ImVec2(center.x + r * 0.46f, center.y - r * 0.32f) };
            draw->AddPolyline(points, 3, brightText, ImDrawFlags_None, 2.2f);
            draw->AddText(ImVec2(textX, textY), doneText, labels[i]);
        } else if (i == current) {
            const ImU32 ring = failed ? redCol : themeCol;
            draw->AddCircleFilled(center, radius, ImGui::GetColorU32(ImVec4(0.0f, 0.0f, 0.0f, 0.55f)), 24);
            draw->AddCircle(center, radius, ring, 24, 2.6f);
            const char number[2] = { static_cast<char>('1' + i), '\0' };
            const ImVec2 size = ImGui::CalcTextSize(number);
            draw->AddText(ImVec2(center.x - size.x * 0.5f, center.y - size.y * 0.5f), brightText, number);
            // Bold: the label drawn twice, a hair apart.
            draw->AddText(ImVec2(textX, textY), brightText, labels[i]);
            draw->AddText(ImVec2(textX + 0.7f, textY), brightText, labels[i]);
        } else {
            draw->AddCircle(center, radius, dimCol, 24, 1.6f);
            const char number[2] = { static_cast<char>('1' + i), '\0' };
            const ImVec2 size = ImGui::CalcTextSize(number);
            draw->AddText(ImVec2(center.x - size.x * 0.5f, center.y - size.y * 0.5f), dimText, number);
            draw->AddText(ImVec2(textX, textY), dimText, labels[i]);
        }
    }

    ImGui::PopID(); // the cursor already sits under the last row item

    return clicked;
}

} // namespace Archipelia
