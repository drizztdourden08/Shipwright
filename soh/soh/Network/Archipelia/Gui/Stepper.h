#pragma once

#ifdef __cplusplus

#include <imgui.h>

namespace Archipelia {

// A vertical stepper (wizard): one circle marker per step with a line between the markers. Done steps are filled with
// the theme colour and hold a check mark, the current step is a ring with its number and a bright label, the steps
// after it are dim. It is only as wide as its widest label needs (StepperWidth), so the page keeps the rest.
//   `current`   0-based index of the current step.
//   `clickable` bit i set = step i can be clicked (it gets a hover tint).
//   `failed`    the current step is drawn in red (a join that stopped there).

float StepperWidth(const char* const* labels, int count);

// Draws the stepper at the cursor. Returns the 0-based index of the clicked step, or -1.
int DrawStepper(const char* id, const char* const* labels, int count, int current, unsigned clickable,
                bool failed = false);

} // namespace Archipelia

#endif // __cplusplus
