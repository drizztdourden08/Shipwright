#pragma once

// Archipelia: in-game bridge of the Archipelago server mode (port plan, batch B4). Internal declarations shared by the
// ApGameBridge*.cpp files. The public entry points (OnItemsReceived, OnLocationsChecked, ApplyDeath) are declared in
// ApInterfaces.h (frozen).
//
// Files:
//   ApGameBridge.cpp        registration, bridge callbacks, connect edge, goal, DeathLink, Anchor sync, scene key
//   ApGameBridgeItems.cpp   receive queue (GI mode and instant mode), index bookkeeping, ice traps
//   ApGameBridgeChecks.cpp  check sending, resend on connect, external checks
//   ApGameBridgeHints.cpp   hint triggers (hint stones, altars, shop slots)
//   ApGameBridgeTexts.cpp   OnOpenText filter hooks for foreign items, merchants and skulltula texts
//
// Behaviour reference: jeromkiller/Shipwright_archipellago (Harkipellago), soh/soh/Network/Archipelago/, used to check
// behaviour only. No code is copied from it.

#ifdef __cplusplus

#include <string>
#include <vector>

#include "soh/Network/Archipelia/Archipelago/ApInterfaces.h"

namespace Archipelia {
namespace ApGameBridge {
namespace Impl {

// True while a bound file is loaded and a play state exists.
bool InGame();

// Emits a notification. prefix/suffix may be empty.
void Notify(const std::string& prefix, const std::string& message, const std::string& suffix);

// Replaces characters the text box cannot draw by "[?]" (AP names are free text).
std::string SanitizeName(const std::string& name);

// Text box colour code ("%p", "%b", ...) for an item class, from ApItemFlags.
const char* ColorFor(unsigned flags);

// The goal was reached (credits scene, Ganon defeated or the win condition check). Sends it once per connect.
void ReachGoal();

// ---- ApGameBridgeItems.cpp
void RegisterItems(bool bound);
// File loaded or connection (re)established: forget the queue and ask the server for the full list again.
void ResyncItems(bool askServer);
// Gives one item at once, without animation (used for checks that must not go through the rando queue).
void GiveRandoItemNow(RandomizerGet item);

// ---- ApGameBridgeChecks.cpp
void RegisterChecks(bool bound);
// Sends every location of the loaded file that is obtained locally and still missing on the server.
void ResendObtainedChecks();
// Remembers locations that are checked on the server so they get opened in game.
void QueueExternalChecks(const std::vector<std::string>& locationNames);
bool WinConditionObtained();

// ---- ApGameBridgeHints.cpp
void RegisterHints(bool bound);

// ---- ApGameBridgeTexts.cpp
void RegisterTexts(bool bound);

} // namespace Impl
} // namespace ApGameBridge
} // namespace Archipelia

#endif // __cplusplus
