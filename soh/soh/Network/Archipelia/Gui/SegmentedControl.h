#pragma once

#ifdef __cplusplus

#include <imgui.h>

namespace Archipelia {

// What a segmented control can carry besides the labels. Every array is `count` long, and any of them may be null.
struct SegmentedOptions {
    const char* const* tooltips = nullptr;     // shown when the segment is hovered
    const bool* disabled = nullptr;            // a disabled segment cannot be picked
    const char* const* disabledTips = nullptr; // shown instead of the tooltip when the segment is disabled
};

// The width of the control: the labels side by side with their padding, no gaps.
float SegmentedControlWidth(const char* const* labels, int count);

// One rounded frame with the segments side by side and thin dividers. The selected segment is filled with the menu's
// theme colour, the others are transparent with a hover tint. `id` must be unique in the window. True when the
// selection changed (*selected is the new index). Wrap it in ImGui::BeginDisabled to lock the whole control.
bool SegmentedControl(const char* id, const char* const* labels, int count, int* selected,
                      const SegmentedOptions& options = SegmentedOptions());

} // namespace Archipelia

#endif // __cplusplus
