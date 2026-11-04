#pragma once

// What the Lobby panel shows of the lobby servers around it, kept fresh on its own:
//   - the lobbies of each browsed server (lobby.browse), asked again every kRefreshMs while the panel is drawn;
//   - the facts of one lobby the player picked or typed (lobby.info): name, Archipelago version, open seats, host
//     approval and the seats the host held for named players.
// Each question is a LobbyProbe on its own short connection, so the game thread never waits. The panel calls Touch()
// in every frame it draws; when a few seconds pass without it, the browser drops its probes and stops the LAN scan.
// Game thread only.

#ifdef __cplusplus

#include <memory>
#include <string>
#include <vector>

#include "LobbyMessages.h"
#include "LobbySession.h"

namespace Archipelia::Lobby {

// What one browsed server said the last time it answered.
struct ServerListing {
    enum class State { Waiting, Ok, Failed };
    State state = State::Waiting; // Waiting: no answer yet
    std::string address;          // host[:port] as it was browsed
    std::string serverName;
    std::vector<BrowsedLobby> lobbies;
    Problem failure;              // Failed: why (LobbyErrorText makes the sentence)
};

// The lobby.info answer for the lobby being checked.
struct LobbyCheck {
    enum class State { Idle, Checking, Ok, Failed };
    State state = State::Idle;
    InfoReply info;   // Ok
    Problem failure;  // Failed
};

class LobbyBrowser {
  public:
    static LobbyBrowser& Instance();

    static constexpr int kRefreshMs = 5000; // the owner's rule: a refresh every 5 s while the panel is on screen
    static constexpr int kCheckDebounceMs = 400;
    static constexpr int kIdleStopMs = 4000; // no Touch() for this long: probes and the LAN scan are dropped

    // The panel was drawn in this frame. Starts the work again after an idle stop.
    void Touch();

    // The servers to browse (host[:port]); empty browses nothing. A server already browsed keeps its listing; one
    // that is new is asked at once; one that left the list is forgotten.
    void SetServers(const std::vector<std::string>& addresses);
    // Asks every browsed server now instead of at the next refresh (the Refresh button).
    void RefreshNow();
    // True while a browse is on its way: the first answer of a server, or a refresh.
    bool Loading();
    // One listing per server, in the order of SetServers.
    std::vector<ServerListing> Listings();

    // The lobby to check: `address` plus a code or a join token. Asked 400 ms after the last change; the same input
    // twice changes nothing. An empty address or an empty ref clears the check.
    void Check(const std::string& address, const LobbyRef& lobby);
    LobbyCheck CheckState();

    // Pumps the probes and starts the refreshes that are due. The accessors above call it.
    void Tick();
    // The game frame hook: when the panel has not called Touch() for kIdleStopMs, drops the probes and stops the LAN
    // scan, so a closed menu costs no traffic.
    void IdleCheck();

  private:
    LobbyBrowser();
    ~LobbyBrowser();
    struct Impl;
    std::unique_ptr<Impl> mImpl;
};

} // namespace Archipelia::Lobby

#endif // __cplusplus
