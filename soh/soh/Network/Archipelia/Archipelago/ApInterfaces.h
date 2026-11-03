#pragma once

// Archipelia: frozen cross-batch contract of the Archipelago server mode (port plan, "Interface rule").
//
// This header holds only declarations. B1 implements ApClient (ApClient.cpp). Later batches implement the namespaces
// at the bottom: ApSeedBuilder (B2), ApSave (B3) and ApGameBridge (B4). Everybody else includes this header and
// links against the earlier batch. After B1 only the project lead may change this file.
//
// Threading: everything runs on the game thread. ApClient::Poll is pumped from OnGameFrameUpdate, so every callback
// and every getter is called from that same thread. No locking anywhere.
//
// Names: AP location names are the SoH location names (Rando::StaticData::GetLocation(rc)->GetName()). AP item names
// are the SoH item names (Rando::StaticData::itemNameToEnum). Foreign names come from the data package of the game
// that owns them.
//
// This header must stay light: it does not include apclient.hpp (see ApClient.h).

#ifdef __cplusplus

#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

#include "soh/Enhancements/randomizer/randomizerTypes.h" // RandomizerCheck, for Randomizer_GetQueuedCheck

namespace Archipelia {

// ---------------------------------------------------------------------------------------------------------------------
// Constants
// ---------------------------------------------------------------------------------------------------------------------

inline constexpr const char* kApGameName = "Ship of Harkinian"; // game name the apworld registers
inline constexpr int kApWorldMajor = 1;                         // slot_data["apworld_version"] must match major.minor
inline constexpr int kApWorldMinor = 4;
inline constexpr int kApItemsHandling = 0b101; // remote items + starting inventory; own items come from the local game
inline constexpr int kApMaxRetries = 3;        // socket errors before the client gives up and reports Failed

// AP item flags (NetworkItem.flags).
enum ApItemFlags : unsigned {
    AP_FLAG_PROGRESSION = 1,
    AP_FLAG_USEFUL = 2,
    AP_FLAG_TRAP = 4,
};

// ---------------------------------------------------------------------------------------------------------------------
// Client state and data
// ---------------------------------------------------------------------------------------------------------------------

enum class ApState {
    Disconnected, // no client, or disconnected on request
    Connecting,   // socket connecting, or connected and waiting for the slot to authenticate. Also while apclientpp
                  // reconnects after a dropped connection
    SlotConnected, // slot authenticated, init data (groups, hints, scouts) still being fetched
    Ready,         // slot connected and ApSnapshot::ready is true
    Failed,        // refused slot, wrong version, too many socket errors. GetError() says why. Client is torn down.
};

// One player of the room.
struct ApPlayer {
    int slot = 0;
    std::string alias;
    std::string name;
    std::string game;
};

// What one of our locations holds, from LocationScouts.
struct ApScout {
    int64_t locationId = 0;
    std::string locationName; // SoH location name
    int64_t itemId = 0;
    std::string itemName; // name in the item owner's game
    std::string itemGame;
    int player = 0; // slot that owns (receives) the item. Equal to ApSnapshot::slot for our own items
    std::string playerName;
    unsigned flags = 0; // ApItemFlags
};

// One target of a slot_data["static_hints"] entry: a location in some player's world.
struct ApStaticHintTarget {
    int player = 0;
    std::string playerName;
    std::string game;
    int64_t locationId = 0;
    std::string locationName; // name in that game
};

using ApGroupMap = std::map<std::string, std::vector<std::string>>; // group name -> member names

// Everything the seed builder and the save binding need. Filled by ApClient::RequestInitData once the slot is
// connected. Valid when ready is true. Kept until the next Connect. Reconnects of the same slot keep it.
struct ApSnapshot {
    bool ready = false;
    std::string uri;
    std::string slotName;
    std::string alias;
    std::string roomSeed; // APClient::get_seed(), the seed_name of the room
    int team = -1;
    int slot = -1; // our player number
    nlohmann::json slotData;
    std::vector<ApPlayer> players;
    std::map<std::string, ApScout> scouts; // our location name -> content. Missing and already checked locations
    std::set<std::string> checkedLocations; // our location names checked on the server. Read at connect, kept current
    std::set<std::string> missingLocations; // as checks are sent (SendLocationChecks) or received
    std::map<std::string, ApGroupMap> itemGroups;     // game -> groups, from _read_item_name_groups_<game>
    std::map<std::string, ApGroupMap> locationGroups; // game -> groups, from _read_location_name_groups_<game>
    std::map<std::string, std::vector<ApStaticHintTarget>> staticHints; // hint name (RH_* name) -> targets
};

// An item the server sends us (ReceivedItems). Index is the position in the server's list for our slot, so the save
// keeps ApSave::LastReceivedIndex and ignores items below it.
struct ApReceivedItem {
    int index = -1;
    int64_t itemId = 0;
    std::string itemName; // SoH item name, as in Rando::StaticData::itemNameToEnum
    int player = 0;       // slot that sent it (0 = server, for starting items and !getitem)
    std::string playerName;
    std::string locationName; // location the item came from, in the sender's game
    unsigned flags = 0;       // ApItemFlags
};

// Hint status values of the AP protocol.
enum class ApHintStatus : int {
    Unspecified = 0,
    NoPriority = 10,
    Avoid = 20,
    Priority = 30,
    Found = 40,
};

// One entry of the server hint list (_read_hints_<team>_<slot>).
struct ApHint {
    int index = 0;
    int receivingPlayer = 0;
    int findingPlayer = 0;
    std::string receivingName;
    std::string findingName;
    std::string itemName;
    std::string locationName;
    std::string entrance;
    int64_t locationId = 0;
    unsigned itemFlags = 0; // ApItemFlags
    bool found = false;
    ApHintStatus status = ApHintStatus::Unspecified;
    bool weReceive = false;
    bool weFind = false;
};

// Console text. Colours follow the AP client convention.
enum class ApTextColor {
    Default,
    White,
    Gray,
    Red,
    Green,
    Yellow,
    Blue,
    Magenta,
    Cyan,
    Plum,
    SlateBlue,
    Salmon,
    Error, // client side error line
    Log,   // client side log line
};

struct ApTextNode {
    std::string text;
    ApTextColor color = ApTextColor::Default;
};

struct ApConsoleLine {
    uint64_t id = 0;             // increasing, never reused during a session
    int sender = -1;             // PrintJSON "slot" (chat), -1 if absent
    int receiving = -1;          // PrintJSON "receiving", -1 if absent
    bool concernsUs = false;     // sender or receiver is our slot
    std::vector<ApTextNode> nodes;
};

// ---------------------------------------------------------------------------------------------------------------------
// Bridge callbacks (registered at runtime, so B1 links without B4)
// ---------------------------------------------------------------------------------------------------------------------

// ApClient never touches game state. It reports through these pointers, all optional. B4 registers
// {ApGameBridge::OnItemsReceived, ApGameBridge::OnLocationsChecked, ApGameBridge::ApplyDeath, ...} with
// ApClient::SetBridge. B3 registers onSlotConnected/onSnapshotReady for the save checks.
struct ApBridgeCallbacks {
    // Items from the server, in index order. Called for every ReceivedItems packet, including the full resend on
    // reconnect and after ApClient::Sync. The callee filters by ApSave::LastReceivedIndex.
    void (*onItemsReceived)(const std::vector<ApReceivedItem>& items) = nullptr;
    // Our locations that are checked on the server (by name): at connect, on !collect, on other releases.
    void (*onLocationsChecked)(const std::vector<std::string>& locationNames) = nullptr;
    // A DeathLink from another slot. Not called for our own bounce.
    void (*onDeathLink)(const std::string& source, const std::string& cause) = nullptr;
    // Slot authenticated, version already checked. Return false to refuse (wrong save or slot): the client then
    // disconnects and reports Failed. Used by B3 to compare roomSeed and slotName with the loaded save.
    bool (*onSlotConnected)(const std::string& roomSeed, const std::string& slotName, int team, int slot) = nullptr;
    // ApSnapshot::ready just became true.
    void (*onSnapshotReady)() = nullptr;
    // The socket dropped or the client was torn down. The snapshot is kept.
    void (*onDisconnected)() = nullptr;
};

// ---------------------------------------------------------------------------------------------------------------------
// Implemented by B2: seed builder. Files Archipelago/ApSeedBuilder.{h,cpp}
// ---------------------------------------------------------------------------------------------------------------------
namespace ApSeedBuilder {
// Turns a ready snapshot into a Rando::Context (settings, placed items, prices, hints), sets SetSpoilerLoaded(true)
// and a deterministic hash. Remembers the snapshot as "pending" until ClearPending. Returns false and fills error
// when slot data is unusable.
bool Build(const ApSnapshot& snapshot, std::string* error = nullptr);
bool HasPending();
// hashIconIndexes of the pending seed, derived from the room seed. Compared with the rando hash of a loaded save.
std::array<uint8_t, 5> PendingHash();
// Added by B1 for B3 ("then clear pending"; the binding stores foreign info from the same snapshot). Valid while
// HasPending(). Null otherwise.
const ApSnapshot* PendingSnapshot();
void ClearPending();
} // namespace ApSeedBuilder

// ---------------------------------------------------------------------------------------------------------------------
// Implemented by B3: save section and binding. File Archipelago/ApSave.{h,cpp}
// ---------------------------------------------------------------------------------------------------------------------

// What the save remembers about a location that holds a foreign item. Keyed by AP location name, never by RC index.
struct ApForeignInfo {
    std::string locationName;
    std::string itemName;
    int player = 0;
    std::string playerName;
    unsigned flags = 0;    // ApItemFlags
    std::string hintGroup; // group name used in hint texts ("Progress Item", "Junk", ...)
};

namespace ApSave {
// True when the loaded file is bound to an AP room (the "archipelia" section exists and holds a slot).
bool IsBound();
// Index of the next item expected from the server, 0 for a fresh file. Items with a lower index are already given.
int LastReceivedIndex();
void SetLastReceivedIndex(int index);
// Null when the location holds no foreign item (or no file is bound).
const ApForeignInfo* ForeignInfo(const std::string& locationName);
} // namespace ApSave

// ---------------------------------------------------------------------------------------------------------------------
// Implemented by B4: in-game bridge. File Archipelago/ApGameBridge.{h,cpp}
// ---------------------------------------------------------------------------------------------------------------------
namespace ApGameBridge {
// Same signatures as ApBridgeCallbacks::onItemsReceived / onLocationsChecked / onDeathLink.
void OnItemsReceived(const std::vector<ApReceivedItem>& items);
void OnLocationsChecked(const std::vector<std::string>& locationNames);
void ApplyDeath(const std::string& source, const std::string& cause);
} // namespace ApGameBridge

} // namespace Archipelia

// Implemented by B4 as a patch in randomizer/hook_handlers.cpp (the only game-side accessor). Returns the
// RandomizerCheck of the item being given, so OnOpenText filters can tell which foreign item text to build.
extern "C" RandomizerCheck Randomizer_GetQueuedCheck();

#endif // __cplusplus
