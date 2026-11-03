#pragma once

#ifdef __cplusplus

#include <memory>
#include <ship/window/gui/GuiWindow.h>

namespace Archipelia {

// Archipelia: the server hint list of our slot (ApClient::GetHints). The receiving player can change the status of a
// hint (priority, avoid, ...), which goes to the server with ApClient::UpdateHint.
class ApHintWindow final : public Ship::GuiWindow {
  public:
    using GuiWindow::GuiWindow;

    void Draw() override;

  protected:
    void InitElement() override {}
    void UpdateElement() override {}
    void DrawElement() override;

  private:
    bool mShowFound = false;
    bool mOnlyMine = false;
};

// Null until the ShipInit function has registered the window. Used by the server panel's button.
std::shared_ptr<Ship::GuiWindow> GetApHintWindow();

} // namespace Archipelia

#endif // __cplusplus
