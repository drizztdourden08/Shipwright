#pragma once

// LAN discovery, the pure half (lobby-protocol README, "Finding a server on the local network", UDP broadcast beacon).
// A server sends a small JSON datagram to UDP port 38291 every 5 s; the sender address of the datagram is the host.
// The record is a hint about a server, not a lobby: it carries no lobby code, and the player still needs the code to
// join. No sockets here (LobbyDiscovery.cpp has them), so tests/lobby can build it.

#ifdef __cplusplus

#include <optional>
#include <string>

namespace Archipelia::Lobby {

inline constexpr int kBeaconPort = 38291;
inline constexpr int kBeaconMaxBytes = 512;
inline constexpr int kBeaconIntervalMs = 5000;
inline constexpr int kBeaconExpiryMs = 15000;

struct Beacon {
    std::string name;  // the name of the server, 1 to 64 printable characters
    std::string id;    // a stable id of the server
    int protocol = 0;  // the highest protocol major the server speaks
    std::string ap;    // the exact Archipelago version of the engine, X.Y.Z
    bool open = false; // at least one lobby is open to join
    int port = 0;      // the lobby port
};

// nullopt for a datagram that is too large, not JSON, not from Archipelia (`app`) or does not fit the schema. Other
// traffic on the port is told apart by `app`.
std::optional<Beacon> ParseBeacon(const std::string& datagram);

// True when the beacon's protocol major is one this client speaks (kProtocolVersion).
bool BeaconCompatible(const Beacon& beacon);

// How good a sender address is to reach a server by: 2 a LAN or public address, 1 link-local (169.254.x.x, fe80:),
// 0 loopback. One server heard from more than one address is listed once, under the best one.
int HostRank(const std::string& host);

// "host:port" for the Server field. An IPv6 host gets brackets.
std::string BeaconAddress(const std::string& host, int port);

} // namespace Archipelia::Lobby

#endif // __cplusplus
