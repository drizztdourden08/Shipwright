#pragma once

// Archipelia: internal state of ApSave, shared by ApSave.cpp (binding, hooks, API) and ApSaveFile.cpp (the SaveManager
// section). Not part of the cross-batch contract: other code uses ApSave.h.

#ifdef __cplusplus

#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "soh/Network/Archipelia/Archipelago/ApInterfaces.h"
#include "soh/SaveManager.h"

namespace Archipelia {
namespace ApSave {
namespace detail {

inline constexpr const char* kSectionName = "archipelia";
inline constexpr int kSectionVersion = 1;

// What the file remembers. Written on the game thread (init, load, bind, SetLastReceivedIndex); read on the game thread
// and, as a copy, by the save thread.
struct SaveState {
    bool bound = false;
    std::string uri;
    std::string slotName;
    std::string roomSeed;
    std::string password;
    int team = -1;
    int slot = -1;
    int lastReceivedIndex = 0;
    std::map<std::string, ApForeignInfo> foreign;
    std::map<std::string, std::vector<ApStaticHintTarget>> staticHints;
};

extern SaveState sState;
extern std::mutex sMutex; // guards sState against the save thread

// SaveManager section callbacks (ApSaveFile.cpp)
void SaveArchipeliaSection(const SaveContext& saveContext, int sectionID, bool fullSave);
void LoadArchipeliaSection();

} // namespace detail
} // namespace ApSave
} // namespace Archipelia

#endif // __cplusplus
