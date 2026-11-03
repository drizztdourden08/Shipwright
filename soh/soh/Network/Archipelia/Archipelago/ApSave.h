#pragma once

// Archipelia: save section and slot binding of the Archipelago server mode (port plan, batch B3).
//
// An AP file is a normal Randomizer file plus an "archipelia" save section that binds it to one room and slot. The
// section holds the connection data, the index of the next server item, the content of the locations that hold a
// foreign item (keyed by AP location name, never by RC index) and the foreign static hint lists. A file without the
// section loads unbound, so vanilla, speedrun, old rando and old AP-less saves are untouched.
//
// The behaviour (what a bound save remembers, check of room seed and slot on connect, auto reconnect after load)
// follows jeromkiller/Shipwright_archipellago (Harkipellago), used as a behaviour reference only. No code is copied
// from it.
//
// IsBound, LastReceivedIndex, SetLastReceivedIndex and ForeignInfo are declared in ApInterfaces.h (frozen). This
// header adds what the other Archipelia code needs beyond that contract.

#ifdef __cplusplus

#include <map>
#include <string>
#include <vector>

#include "soh/Network/Archipelia/Archipelago/ApInterfaces.h"

namespace Archipelia {
namespace ApSave {

// Connection data of the bound file. Empty when not bound.
const std::string& Uri();
const std::string& SlotName();
const std::string& RoomSeed();

// slot_data["static_hints"] of the bound file: hint name (RH_* name) -> targets in other players' worlds.
const std::map<std::string, std::vector<ApStaticHintTarget>>& StaticHints();

// Why the last save check refused a connection ("wrong room", "wrong slot"), empty when everything is fine. Cleared
// when a file is loaded or a connection passes the check.
const std::string& StatusText();

// Adds onSlotConnected and onSnapshotReady to the callback set. ApClient::SetBridge replaces the whole set, so the
// code that calls SetBridge (B4) must call this on the struct it passes, and must not overwrite those two members.
void FillBridge(ApBridgeCallbacks& bridge);

} // namespace ApSave
} // namespace Archipelia

#endif // __cplusplus
