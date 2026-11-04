#pragma once

#ifdef __cplusplus

namespace SohGui {
class SohMenu;
}

namespace Archipelia {

// Registers the "Archipelia" section in the SoH menu, right after Network.
void AddArchipeliaMenu(SohGui::SohMenu& menu);

// True while a lobby session or room (lobby mode) or an Archipelago connection (server mode) is going: the page then
// follows the session and the player cannot pick the earlier steps. The autotest asks it before it forces a step.
bool PageInSession();

} // namespace Archipelia

#endif // __cplusplus
