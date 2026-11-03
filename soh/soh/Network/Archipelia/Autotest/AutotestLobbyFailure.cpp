// Archipelia autotest: a lobby generation failure that the host does not retry (moved out of Autotest.cpp).
#include "Autotest.h"

#include <chrono>

#include "soh/Network/Archipelia/Lobby/LobbyMode.h"

namespace Archipelia::Autotest {

namespace {

using Clock = std::chrono::steady_clock;
namespace LobbyMode = Lobby::LobbyMode;

// A failed generation does not end the lobby session (the host may start again and lobby.started still follows), so
// the autotest gives it a grace period: when LobbyView::lastFailure stays set and no lobby.started follows within
// this long, the run fails with the server's reason. A new failure text restarts the wait.
constexpr std::chrono::seconds kGenerationRetryWait{ 15 };
bool sGenerationFailureSeen = false;
std::string sGenerationFailureText;
Clock::time_point sGenerationFailureAt;

} // namespace

std::string GenerationFailureText(bool lobbyJoined) {
    if (!lobbyJoined) {
        return std::string();
    }
    const Lobby::LobbyView view = LobbyMode::State();
    if (!view.lastFailure || view.phase == Lobby::LobbyPhase::Started) {
        sGenerationFailureSeen = false;
        return std::string();
    }
    const Clock::time_point now = Clock::now();
    if (!sGenerationFailureSeen || sGenerationFailureText != view.lastFailure->message) {
        sGenerationFailureSeen = true;
        sGenerationFailureText = view.lastFailure->message;
        sGenerationFailureAt = now;
        return std::string();
    }
    if (now - sGenerationFailureAt < kGenerationRetryWait) {
        return std::string();
    }
    return "the lobby failed to start the room and the host did not try again within 15 s: " + sGenerationFailureText;
}

} // namespace Archipelia::Autotest
