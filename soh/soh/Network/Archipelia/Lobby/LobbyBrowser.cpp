#include "LobbyBrowser.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <memory>

#include <ship/Context.h>

#include "LobbyDiscovery.h"
#include "LobbyProbe.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/ShipInit.hpp"

namespace Archipelia::Lobby {

namespace {

using Clock = std::chrono::steady_clock;

constexpr int kHoldFailures = 2; // a server that answered before keeps its list through one failed refresh

struct Slot {
    std::string address;
    std::unique_ptr<LobbyProbe> probe;
    ServerListing listing;
    Clock::time_point lastStart;
    bool started = false;
    int failures = 0;
};

std::string CaFile() {
    const std::string cert = Ship::Context::LocateFileAcrossAppDirs("networking/cacert.pem");
    std::error_code ec;
    return !cert.empty() && std::filesystem::exists(cert, ec) ? cert : std::string();
}

bool SameRef(const LobbyRef& a, const LobbyRef& b) {
    return a.code == b.code && a.joinToken == b.joinToken;
}

} // namespace

struct LobbyBrowser::Impl {
    std::vector<Slot> slots;
    bool active = false;
    Clock::time_point touched;

    std::string checkAddress;
    LobbyRef checkRef;
    Clock::time_point checkChanged;
    bool checkStarted = false;
    std::unique_ptr<LobbyProbe> checkProbe;
    LobbyCheck check;

    bool Wanted() const { return !checkAddress.empty() && (!checkRef.code.empty() || !checkRef.joinToken.empty()); }

    void Start(Slot& slot) {
        slot.probe = LobbyProbe::Browse(slot.address, CaFile());
        slot.lastStart = Clock::now();
        slot.started = true;
    }

    void Take(Slot& slot, const ProbeResult& result) {
        ServerListing& listing = slot.listing;
        if (result.state == ProbeResult::State::Done && result.answer.kind == ProbeOutcome::Kind::Browse) {
            slot.failures = 0;
            listing.state = ServerListing::State::Ok;
            listing.serverName = result.answer.browse.serverName;
            listing.lobbies = result.answer.browse.lobbies;
            listing.failure = Problem();
            return;
        }
        slot.failures++;
        listing.failure = result.failure;
        if (listing.state == ServerListing::State::Ok && slot.failures < kHoldFailures) {
            return; // one lost refresh does not empty a list the player is looking at
        }
        listing.state = ServerListing::State::Failed;
        listing.lobbies.clear();
    }

    void PumpBrowse() {
        const Clock::time_point now = Clock::now();
        for (Slot& slot : slots) {
            if (slot.probe) {
                const ProbeResult result = slot.probe->Result();
                if (result.state == ProbeResult::State::Running) {
                    continue;
                }
                slot.probe.reset();
                Take(slot, result);
            }
            if (!slot.started || now - slot.lastStart >= std::chrono::milliseconds(kRefreshMs)) {
                Start(slot);
            }
        }
    }

    void PumpCheck() {
        if (!Wanted()) {
            check = LobbyCheck();
            return;
        }
        if (checkProbe) {
            const ProbeResult result = checkProbe->Result();
            if (result.state == ProbeResult::State::Running) {
                return;
            }
            checkProbe.reset();
            if (result.state == ProbeResult::State::Done && result.answer.kind == ProbeOutcome::Kind::Info) {
                check.state = LobbyCheck::State::Ok;
                check.info = result.answer.info;
            } else {
                check.state = LobbyCheck::State::Failed;
                check.failure = result.failure;
            }
            return;
        }
        if (!checkStarted && Clock::now() - checkChanged >= std::chrono::milliseconds(kCheckDebounceMs)) {
            checkProbe = LobbyProbe::Info(checkAddress, checkRef, CaFile());
            checkStarted = true;
        }
    }

    void Idle() {
        active = false;
        slots.clear();
        checkProbe.reset();
        checkStarted = false; // asked again when the panel comes back
        if (Wanted()) {
            check = LobbyCheck();
            check.state = LobbyCheck::State::Checking;
        }
        LobbyDiscovery::Instance().Stop();
    }
};

LobbyBrowser::LobbyBrowser() : mImpl(std::make_unique<Impl>()) {}
LobbyBrowser::~LobbyBrowser() = default;

LobbyBrowser& LobbyBrowser::Instance() {
    static LobbyBrowser instance;
    return instance;
}

void LobbyBrowser::Touch() {
    Impl& d = *mImpl;
    d.touched = Clock::now();
    d.active = true;
}

void LobbyBrowser::SetServers(const std::vector<std::string>& addresses) {
    Impl& d = *mImpl;
    std::vector<Slot> next;
    for (const std::string& address : addresses) {
        const bool duplicate = std::any_of(next.begin(), next.end(), [&](const Slot& s) { return s.address == address; });
        if (duplicate) {
            continue;
        }
        const auto have = std::find_if(d.slots.begin(), d.slots.end(), [&](const Slot& s) { return s.address == address; });
        if (have != d.slots.end()) {
            next.push_back(std::move(*have));
        } else {
            Slot slot;
            slot.address = address;
            slot.listing.address = address;
            next.push_back(std::move(slot));
        }
    }
    d.slots = std::move(next);
}

void LobbyBrowser::RefreshNow() {
    for (Slot& slot : mImpl->slots) {
        if (!slot.probe) {
            mImpl->Start(slot);
        }
    }
}

bool LobbyBrowser::Loading() {
    Tick();
    for (const Slot& slot : mImpl->slots) {
        if (slot.probe) {
            return true;
        }
    }
    return false;
}

std::vector<ServerListing> LobbyBrowser::Listings() {
    Tick();
    std::vector<ServerListing> out;
    for (const Slot& slot : mImpl->slots) {
        out.push_back(slot.listing);
    }
    return out;
}

void LobbyBrowser::Check(const std::string& address, const LobbyRef& lobby) {
    Impl& d = *mImpl;
    if (address == d.checkAddress && SameRef(lobby, d.checkRef)) {
        return;
    }
    d.checkAddress = address;
    d.checkRef = lobby;
    d.checkProbe.reset();
    d.checkStarted = false;
    d.checkChanged = Clock::now();
    d.check = LobbyCheck();
    if (d.Wanted()) {
        d.check.state = LobbyCheck::State::Checking;
    }
}

LobbyCheck LobbyBrowser::CheckState() {
    Tick();
    return mImpl->check;
}

void LobbyBrowser::Tick() {
    Impl& d = *mImpl;
    if (!d.active) {
        return;
    }
    d.PumpBrowse();
    d.PumpCheck();
}

void LobbyBrowser::IdleCheck() {
    Impl& d = *mImpl;
    if (d.active && Clock::now() - d.touched > std::chrono::milliseconds(kIdleStopMs)) {
        d.Idle();
    }
}

namespace {

// Drops the probes and the LAN scan once the panel has not been drawn for a while.
void RegisterBrowserIdle() {
    COND_HOOK(OnGameFrameUpdate, true, []() { LobbyBrowser::Instance().IdleCheck(); });
}

RegisterShipInitFunc sRegisterBrowserIdle(RegisterBrowserIdle);

} // namespace

} // namespace Archipelia::Lobby
