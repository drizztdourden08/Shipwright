#pragma once

#ifdef __cplusplus

#include <memory>
#include <ship/window/gui/GuiWindow.h>

namespace Archipelia {

// Archipelia: small always-on-top connection indicator (a coloured dot and one line of text). Shown while its window
// CVar is on. The status lives in ApClient memory, never in a CVar.
class ApStatusOverlay final : public Ship::GuiWindow {
  public:
    using GuiWindow::GuiWindow;

    void Draw() override;

  protected:
    void InitElement() override {}
    void UpdateElement() override {}
    void DrawElement() override;
};

// Null until the ShipInit function has registered the window. Used by the server panel's toggle.
std::shared_ptr<Ship::GuiWindow> GetApStatusOverlay();

} // namespace Archipelia

#endif // __cplusplus
