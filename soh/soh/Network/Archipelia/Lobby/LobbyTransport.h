#pragma once

// WebSocket transport of the lobby client (docs/archipelia/TRANSPORT.md, point 3): websocketpp + standalone asio +
// OpenSSL, on its own io thread. This header does not include websocketpp or asio.
//
// TLS rules of the protocol: a bare address tries wss:// first and falls back to ws:// only when the TLS connection
// could not be made. A certificate that is not acceptable ends the attempt, with no fallback. Acceptable means:
// the chain verifies against the CA bundle and matches the host name, or the certificate's SHA-256 fingerprint equals
// the pinned one, or no fingerprint is pinned yet (trust on first use: Fingerprint() tells what to pin). A self-signed
// LAN server therefore works, and a changed certificate is refused.
//
// Every callback in TransportEvents runs on the io thread. LobbyClient only queues from them.

#ifdef __cplusplus

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace Archipelia::Lobby {

struct LobbyAddress {
    std::string scheme; // "", "ws" or "wss"
    std::string host;   // without brackets
    int port = 0;
};

// host, host:port, [v6]:port, ws://host[:port][/], wss://... The default port is 38290. nullopt when unusable.
std::optional<LobbyAddress> ParseLobbyAddress(const std::string& text);
bool IsLoopbackHost(const std::string& host);

struct TransportClose {
    int code = 0;               // WebSocket close code from the server, 0 when none (never opened, dropped)
    bool opened = false;        // the lobby handshake had completed
    std::string certRejected;   // non-empty: the TLS certificate was refused, this says why
};

struct TransportEvents {
    std::function<void()> onOpen;
    std::function<void(const std::string& text)> onText;
    std::function<void(const TransportClose& info)> onClosed;
};

class LobbyTransport {
  public:
    LobbyTransport(TransportEvents events, std::string caFile);
    ~LobbyTransport();
    LobbyTransport(const LobbyTransport&) = delete;
    LobbyTransport& operator=(const LobbyTransport&) = delete;

    // Starts a connection (any thread). A running one is closed first. pinnedFingerprint: lowercase hex SHA-256 of
    // the certificate trusted for this host, empty = trust on first use.
    void Connect(const std::string& address, const std::string& pinnedFingerprint);
    void Send(std::string text);   // any thread, text frame
    void Close();                  // any thread
    void Post(std::function<void()> fn);                      // run on the io thread
    void PostAfter(int milliseconds, std::function<void()> fn); // run on the io thread later
    size_t Buffered() const;       // bytes queued for sending; call on the io thread only

    std::string Fingerprint() const; // SHA-256 (hex) of the server certificate of the last TLS connection, else empty

  private:
    struct Impl;
    std::unique_ptr<Impl> mImpl;
};

} // namespace Archipelia::Lobby

#endif // __cplusplus
