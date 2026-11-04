#pragma once

#ifdef __cplusplus

#include <cstdarg>
#include <string>

#include <imgui.h>

// Small text helpers shared by the Archipelia panels and windows.
namespace Archipelia {

// 'text' cut to fit 'width' pixels in the current font, with "..." at the end when it had to be cut (and *cut set).
// Never splits a UTF-8 character.
inline std::string FitText(const std::string& text, float width, bool* cut = nullptr) {
    if (cut != nullptr) {
        *cut = false;
    }
    if (width <= 0.0f || ImGui::CalcTextSize(text.c_str()).x <= width) {
        return text;
    }
    if (cut != nullptr) {
        *cut = true;
    }
    const float dots = ImGui::CalcTextSize("...").x;
    size_t end = text.size();
    while (end > 0) {
        end--;
        while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) {
            end--;
        }
        if (ImGui::CalcTextSize(text.c_str(), text.c_str() + end).x + dots <= width) {
            break;
        }
    }
    return text.substr(0, end) + "...";
}

// The first non empty line of 'text', trimmed. Empty when there is none.
inline std::string FirstLine(const std::string& text) {
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) {
            end = text.size();
        }
        const size_t first = text.find_first_not_of(" \t\r", start);
        if (first != std::string::npos && first < end) {
            const size_t last = text.find_last_not_of(" \t\r", end - 1);
            return text.substr(first, last - first + 1);
        }
        start = end + 1;
    }
    return std::string();
}

// Shows 'text' as a wrapped tooltip.
inline void WrappedTooltip(const std::string& text) {
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

// Coloured or dimmed printf text that wraps at the right edge of the column instead of running past it.
inline void WrappedColored(const ImVec4& color, const char* fmt, ...) IM_FMTARGS(2);
inline void WrappedColored(const ImVec4& color, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColoredV(color, fmt, args);
    ImGui::PopTextWrapPos();
    va_end(args);
}

inline void WrappedDisabled(const char* fmt, ...) IM_FMTARGS(1);
inline void WrappedDisabled(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabledV(fmt, args);
    ImGui::PopTextWrapPos();
    va_end(args);
}

// One line of text that is cut with "..." to the width left in the row. On hover the full text shows as a tooltip
// when it was cut, or 'tooltip' when it is given.
inline void EllipsisText(const std::string& text, const std::string& tooltip = std::string()) {
    bool cut = false;
    const std::string shown = FitText(text, ImGui::GetContentRegionAvail().x, &cut);
    ImGui::TextUnformatted(shown.c_str());
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && (cut || !tooltip.empty())) {
        WrappedTooltip(tooltip.empty() ? text : tooltip);
    }
}

} // namespace Archipelia

#endif
