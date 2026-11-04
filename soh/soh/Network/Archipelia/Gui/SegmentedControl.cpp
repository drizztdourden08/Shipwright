#include "SegmentedControl.h"

#include "soh/SohGui/SohGui.hpp"
#include "soh/SohGui/UIWidgets.hpp"

namespace Archipelia {

namespace {

constexpr float kPadX = 14.0f; // left and right padding of a label
constexpr float kPadY = 8.0f;  // same vertical padding as UIWidgets::Button, so a label row lines up with it
constexpr float kRounding = 5.0f;
constexpr int kMaxSegments = 8;

float SegmentWidth(const char* label) {
    return ImGui::CalcTextSize(label, nullptr, true).x + kPadX * 2.0f;
}

} // namespace

float SegmentedControlWidth(const char* const* labels, int count) {
    float width = 0.0f;
    for (int i = 0; i < count; i++) {
        width += SegmentWidth(labels[i]);
    }
    return width;
}

bool SegmentedControl(const char* id, const char* const* labels, int count, int* selected,
                      const SegmentedOptions& options) {
    const int shown = count < kMaxSegments ? count : kMaxSegments;
    ImGui::PushID(id);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float height = ImGui::GetTextLineHeight() + kPadY * 2.0f;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec4 theme = UIWidgets::ColorValues.at(THEME_COLOR);
    bool changed = false;
    float x = origin.x;

    // The items first (they decide hover and click), then the frame and the text over them.
    struct Cell {
        float left, right;
        bool hovered;
        bool off;
    };
    Cell cells[kMaxSegments];
    for (int i = 0; i < shown; i++) {
        const float width = SegmentWidth(labels[i]);
        ImGui::SetCursorScreenPos(ImVec2(x, origin.y));
        ImGui::PushID(i);
        const bool off = options.disabled != nullptr && options.disabled[i];
        const bool pressed = ImGui::InvisibleButton("##seg", ImVec2(width, height));
        const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
        ImGui::PopID();
        if (pressed && !off && i != *selected) {
            *selected = i;
            changed = true;
        }
        if (hovered) {
            const char* tip = off ? (options.disabledTips != nullptr ? options.disabledTips[i] : nullptr)
                                  : (options.tooltips != nullptr ? options.tooltips[i] : nullptr);
            if (tip != nullptr && tip[0] != '\0') {
                ImGui::SetTooltip("%s", tip);
            }
        }
        cells[i] = { x, x + width, hovered, off };
        x += width;
    }

    const ImVec2 end(x, origin.y + height);
    for (int i = 0; i < shown; i++) {
        const Cell& cell = cells[i];
        ImDrawFlags corners = ImDrawFlags_RoundCornersNone;
        if (shown == 1) {
            corners = ImDrawFlags_RoundCornersAll;
        } else if (i == 0) {
            corners = ImDrawFlags_RoundCornersLeft;
        } else if (i == shown - 1) {
            corners = ImDrawFlags_RoundCornersRight;
        }
        const bool isSelected = i == *selected;
        if (isSelected) {
            draw->AddRectFilled(ImVec2(cell.left, origin.y), ImVec2(cell.right, end.y), ImGui::GetColorU32(theme),
                                kRounding, corners);
        } else if (cell.hovered && !cell.off) {
            draw->AddRectFilled(ImVec2(cell.left, origin.y), ImVec2(cell.right, end.y),
                                ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.10f)), kRounding, corners);
        }
        if (i > 0 && !isSelected && i - 1 != *selected) {
            draw->AddLine(ImVec2(cell.left, origin.y + 4.0f), ImVec2(cell.left, end.y - 4.0f),
                          ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.18f)));
        }
        const float alpha = cell.off ? 0.35f : (isSelected ? 1.0f : 0.78f);
        draw->AddText(ImVec2(cell.left + kPadX, origin.y + kPadY), ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, alpha)),
                      labels[i]);
    }
    draw->AddRect(origin, end, ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.30f)), kRounding,
                  ImDrawFlags_RoundCornersAll, 1.0f);

    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(end.x - origin.x, height));
    ImGui::PopID();
    return changed;
}

} // namespace Archipelia
