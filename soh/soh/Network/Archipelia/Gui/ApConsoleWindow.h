#pragma once

#ifdef __cplusplus

#include <cstdint>
#include <memory>
#include <ship/window/gui/GuiWindow.h>

namespace Archipelia {

// Archipelia: console of the Archipelago server mode. Shows the print-json lines of ApClient's ring buffer in their
// colours, wrapped at word boundaries, and sends the input box as a chat message or "!command" (for example !help).
class ApConsoleWindow final : public Ship::GuiWindow {
  public:
    using GuiWindow::GuiWindow;

    void Draw() override;

  protected:
    void InitElement() override {}
    void UpdateElement() override {}
    void DrawElement() override;

  private:
    void DrawLines();
    void Submit();

    uint64_t mLastSerial = 0;
    bool mStickToBottom = true;
    int mFollowFrames = 3;
    bool mFocusInput = false;
    char mInput[512] = {};
};

// Null until the ShipInit function has registered the window. Used by the server panel's button.
std::shared_ptr<Ship::GuiWindow> GetApConsoleWindow();

} // namespace Archipelia

#endif // __cplusplus
