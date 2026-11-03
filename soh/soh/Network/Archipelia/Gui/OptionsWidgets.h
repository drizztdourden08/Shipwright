#pragma once

#ifdef __cplusplus

#include <string>

#include <imgui.h>

#include "soh/Network/Archipelia/Gui/OptionsState.h"
#include "soh/Network/Archipelia/Options/OptionSchema.h"

namespace Archipelia {

// Draws the widget of one option row (label, input, description as tooltip) and writes a change straight to the
// state. Returns true when the value changed this frame. The row is chosen only from the option's kind, so a new
// option in the schema needs no code here.
bool DrawOptionWidget(const OptionDef& def, OptionsState& state);

// A multi line text box over a std::string (grows the string as the player types). Drawn in the monospace font
// of the menu when 'monospace' is set. Returns true when the text was edited.
bool InputMultiline(const char* id, std::string& text, const ImVec2& size, bool readOnly, bool monospace);

} // namespace Archipelia

#endif
