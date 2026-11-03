#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN // keep winsock.h out, asio needs winsock2.h
#endif
#endif

#include "LobbyDiscovery.h"

#include <asio/io_context.hpp>
#include <asio/ip/udp.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <map>
#include <mutex>
#include <thread>

namespace Archipelia::Lobby {

namespace {
using Clock = std::chrono::steady_clock;

struct Entry {
    DiscoveredServer server;
    Clock::time_point seen;
    int order = 0;
};
} // namespace

struct LobbyDiscovery::Impl {
    std::mutex mutex;
    std::unique_ptr<asio::io_context> io;
    std::unique_ptr<asio::ip::udp::socket> socket;
    std::thread thread;
    std::array<char, kBeaconMaxBytes + 64> buffer{};
    asio::ip::udp::endpoint sender;
    std::map<std::string, Entry> table; // host + id
    std::string error;
    bool running = false;
    Clock::time_point started;
    int counter = 0;

    ~Impl() { Halt(); }

    // Joins the io thread. Call without the mutex.
    void Halt() {
        if (io) {
            io->stop();
        }
        if (thread.joinable()) {
            thread.join();
        }
        socket.reset();
        io.reset();
    }

    void Receive() {
        socket->async_receive_from(asio::buffer(buffer), sender, [this](const asio::error_code& ec, size_t length) {
            if (ec == asio::error::operation_aborted) {
                return;
            }
            if (!ec) {
                Take(std::string(buffer.data(), length));
            }
            if (socket && socket->is_open()) {
                Receive();
            }
        });
    }

    void Take(const std::string& datagram) {
        const std::optional<Beacon> beacon = ParseBeacon(datagram);
        if (!beacon) {
            return; // other traffic on the port
        }
        asio::error_code ignored;
        const std::string host = sender.address().to_string(ignored);
        const std::string key = host + "/" + beacon->id;
        std::lock_guard<std::mutex> lock(mutex);
        Entry& entry = table[key];
        if (entry.order == 0) {
            entry.order = ++counter;
        }
        entry.seen = Clock::now();
        entry.server.beacon = *beacon;
        entry.server.host = host;
        entry.server.address = BeaconAddress(host, beacon->port);
        entry.server.compatible = BeaconCompatible(*beacon);
    }
};

LobbyDiscovery::LobbyDiscovery() : mImpl(std::make_unique<Impl>()) {}
LobbyDiscovery::~LobbyDiscovery() = default;

LobbyDiscovery& LobbyDiscovery::Instance() {
    static LobbyDiscovery instance;
    return instance;
}

void LobbyDiscovery::Start() {
    Impl& d = *mImpl;
    if (Running()) {
        return;
    }
    d.Halt(); // a finished scan still holds its thread
    {
        std::lock_guard<std::mutex> lock(d.mutex);
        d.table.clear();
        d.error.clear();
        d.counter = 0;
    }
    try {
        d.io = std::make_unique<asio::io_context>();
        d.socket = std::make_unique<asio::ip::udp::socket>(*d.io);
        const asio::ip::udp::endpoint any(asio::ip::udp::v4(), static_cast<unsigned short>(kBeaconPort));
        d.socket->open(any.protocol());
        d.socket->set_option(asio::socket_base::reuse_address(true)); // another client on this computer may listen too
        d.socket->bind(any);
    } catch (const std::exception&) {
        d.socket.reset();
        d.io.reset();
        std::lock_guard<std::mutex> lock(d.mutex);
        d.error = "Could not listen for servers on this network (UDP port " + std::to_string(kBeaconPort) +
                  "). Another program may be using it, or a firewall blocks it. Type the server address instead.";
        return;
    }
    d.Receive();
    d.thread = std::thread([&d] {
        try {
            d.io->run();
        } catch (...) {
        }
    });
    std::lock_guard<std::mutex> lock(d.mutex);
    d.running = true;
    d.started = Clock::now();
}

void LobbyDiscovery::Stop() {
    Impl& d = *mImpl;
    d.Halt();
    std::lock_guard<std::mutex> lock(d.mutex);
    d.running = false;
}

bool LobbyDiscovery::Running() {
    Impl& d = *mImpl;
    bool expired = false;
    {
        std::lock_guard<std::mutex> lock(d.mutex);
        if (!d.running) {
            return false;
        }
        expired = Clock::now() - d.started >= std::chrono::milliseconds(kScanMs);
    }
    if (expired) {
        Stop();
        return false;
    }
    return true;
}

std::string LobbyDiscovery::Error() {
    std::lock_guard<std::mutex> lock(mImpl->mutex);
    return mImpl->error;
}

std::vector<DiscoveredServer> LobbyDiscovery::Servers() {
    Impl& d = *mImpl;
    std::vector<const Entry*> entries;
    std::vector<DiscoveredServer> out;
    std::lock_guard<std::mutex> lock(d.mutex);
    const Clock::time_point now = Clock::now();
    for (const auto& item : d.table) {
        const bool stale = d.running && now - item.second.seen > std::chrono::milliseconds(kBeaconExpiryMs);
        if (!stale) {
            entries.push_back(&item.second);
        }
    }
    std::sort(entries.begin(), entries.end(), [](const Entry* a, const Entry* b) { return a->order < b->order; });
    for (const Entry* entry : entries) {
        out.push_back(entry->server);
    }
    return out;
}

} // namespace Archipelia::Lobby
