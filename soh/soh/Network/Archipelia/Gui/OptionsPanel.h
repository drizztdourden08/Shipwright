#pragma once

#ifdef __cplusplus

namespace Archipelia {

// Draws the whole Options page of the Archipelia tab: slot name, preset and YAML toolbar, the options grouped as
// the schema says, and the live YAML preview. Meant to be called from a WIDGET_CUSTOM function every frame.
void DrawOptionsPanel();

} // namespace Archipelia

#endif
