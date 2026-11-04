#pragma once

#ifdef __cplusplus

#include <algorithm>

#include <imgui.h>

// Layout helpers of the Archipelia page (rows with the label on the left and the controls on the right, the action
// line under the container).
namespace Archipelia {

// Width of a UIWidgets::Button with Sizes::Inline: the text before "##" plus the 10 px button padding on each side.
inline float InlineButtonWidth(const char* label) {
    return ImGui::CalcTextSize(label, nullptr, true).x + 20.0f;
}

// The width of the text box of a label-left / box-right row: up to 20 font sizes, less when the region is narrower.
inline float RowInputWidth(const char* label) {
    const float labelWidth = ImGui::CalcTextSize(label).x + ImGui::GetStyle().ItemSpacing.x;
    return std::max(ImGui::GetFontSize() * 4.0f,
                    std::min(ImGui::GetFontSize() * 20.0f, ImGui::GetContentRegionAvail().x - labelWidth));
}

// Starts a "space-between" row: `label` at the left edge, then the cursor moves so that a control `controlWidth` wide
// ends at the right edge of the region. The caller draws the control. `framePadY` is the vertical padding of that
// control (8 for a button, 6 for an input), so the label sits on the same baseline.
inline void BeginSpaceBetweenRow(const char* label, float controlWidth, float framePadY = 8.0f) {
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, framePadY));
    ImGui::AlignTextToFramePadding();
    ImGui::PopStyleVar();
    ImGui::TextUnformatted(label);
    ImGui::SameLine();
    const float room = ImGui::GetContentRegionAvail().x - controlWidth;
    if (room > 0.0f) {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + room);
    }
}

// The line under the container: the status text on the left (wrapped to the cell), the action button on the right.
// BeginActionLine starts it in the status cell; NextActionCell moves to the button cell; EndActionLine closes it.
inline float ActionButtonWidth() {
    return ImGui::GetFontSize() * 10.0f;
}

// The "Back" button left of the action button on the Join lobby / Connect step.
inline float BackButtonWidth() {
    return ImGui::GetFontSize() * 5.0f;
}

// `withBack`: the button cell also holds a Back button (DrawBackButton) before the action button.
inline bool BeginActionLine(const char* id, bool withBack = false) {
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_None)) {
        return false;
    }
    const float buttons =
        ActionButtonWidth() + (withBack ? BackButtonWidth() + ImGui::GetStyle().ItemSpacing.x : 0.0f);
    ImGui::TableSetupColumn("##status", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("##action", ImGuiTableColumnFlags_WidthFixed, buttons);
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    return true;
}

inline void NextActionCell() {
    ImGui::TableNextColumn();
}

inline void EndActionLine() {
    ImGui::EndTable();
}

} // namespace Archipelia

#endif // __cplusplus
