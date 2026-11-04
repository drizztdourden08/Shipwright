#pragma once

// A probe asks a lobby server one question on a connection of its own and closes it: lobby.browse ("which lobbies
// does this server show?") or lobby.info ("what is this lobby like?"). It never joins anything, sends no hello and
// holds no token. LobbyBrowser (the Lobby panel's list) runs probes; the join itself is LobbyClient.
//
// The connection is the same LobbyTransport as the join (wss first, ws as the fallback, trust on first use). The
// answer is read on the game thread with Result(), which also gives up after kTimeoutMs. Destroy a probe on the
// game thread (never from a transport callback): the destructor joins the io thread.

#ifdef __cplusplus

#include <memory>
#include <string>

#include "LobbyMessages.h"
#include "LobbySession.h"

namespace Archipelia::Lobby {

struct ProbeResult {
    enum class State { Running, Done, Failed };
    State state = State::Running;
    ProbeOutcome answer; // Done: Kind::Browse or Kind::Info
    // Failed: the protocol's error code and message, or one of this client's own: connection-failed, closed-early,
    // tls-certificate-rejected, bad-frame, probe-timeout, and browse-unsupported (a server older than 1.5.0, which
    // answers lobby.browse with bad-message).
    Problem failure;
};

class LobbyProbe {
  public:
    static constexpr int kTimeoutMs = 6000;

    // Starts at once. `address` is host[:port] (ws:// and wss:// accepted), `caFile` the CA bundle or empty.
    static std::unique_ptr<LobbyProbe> Browse(const std::string& address, const std::string& caFile);
    static std::unique_ptr<LobbyProbe> Info(const std::string& address, const LobbyRef& lobby, const std::string& caFile);
    ~LobbyProbe();
    LobbyProbe(const LobbyProbe&) = delete;
    LobbyProbe& operator=(const LobbyProbe&) = delete;

    // Game thread. Running until the server answered, the connection failed or kTimeoutMs passed.
    ProbeResult Result();

  private:
    LobbyProbe();
    struct Impl;
    std::unique_ptr<Impl> mImpl;
    void Begin(const std::string& address, nlohmann::json question, bool browse, const std::string& caFile);
};

} // namespace Archipelia::Lobby

#endif // __cplusplus
