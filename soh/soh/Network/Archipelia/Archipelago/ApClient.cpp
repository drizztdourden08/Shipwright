#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN // keep winsock.h out, asio needs winsock2.h
#endif
#endif

#include "ApClient.h"

#include <apuuid.hpp> // include in this file only: it defines non-inline functions
#include <apclient.hpp>

#include <chrono>
#include <filesystem>

#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <spdlog/spdlog.h>

#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Network/Archipelia/Options/ApCVars.h"
#include "soh/ShipInit.hpp"

namespace Archipelia {

namespace {
constexpr int64_t kDeathEchoWindowMs = 10000;

// apclientpp throws when a send hits a closed socket; the game must never see that.
template <typename F> bool Safe(F&& f) {
    try {
        return f();
    } catch (const std::exception& e) {
        SPDLOG_WARN("[Archipelia] {}", e.what());
        return false;
    }
}
} // namespace

ApClient::ApClient() = default;
ApClient::~ApClient() = default;

ApClient& ApClient::GetInstance() {
    static ApClient instance;
    return instance;
}

void ApClient::SetBridge(const ApBridgeCallbacks& bridge) {
    mBridge = bridge;
}

int64_t ApClient::NowMs() const {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

// ---------------------------------------------------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------------------------------------------------

bool ApClient::Connect(const std::string& uri, const std::string& slotName, const std::string& password) {
    if (mInPoll) {
        mError = "Cannot connect from inside a client callback.";
        return false;
    }
    if (uri.empty() || slotName.empty()) {
        mError = "Server address and slot name are required.";
        return false;
    }

    Teardown(ApState::Disconnected);

    mUri = uri;
    mSlotName = slotName;
    mPassword = password;
    mError.clear();
    mRetries = 0;
    mGoalSent = false;
    mDeathLink = CVarGetInteger(CVAR_AP_DEATH_LINK, 0) != 0;

    const std::string uuid = ap_get_uuid(Ship::Context::GetPathRelativeToAppDirectory("ap-client-uuid"));
    std::string cert = Ship::Context::LocateFileAcrossAppDirs("networking/cacert.pem");
    if (!std::filesystem::exists(cert)) {
        SPDLOG_WARN("[Archipelia] networking/cacert.pem not found, using the system certificate store");
        cert.clear();
    }

    try {
        mClient = std::make_unique<APClient>(uuid, kApGameName, uri, cert);
    } catch (const std::exception& e) {
        Fail(std::string("Could not start the client: ") + e.what());
        return false;
    }
    RegisterApClientHandlers(*this);

    mState = ApState::Connecting;
    AddConsoleMessage("Connecting to " + uri + " ...");
    return true;
}

void ApClient::Disconnect() {
    if (mInPoll) {
        mTeardownPending = true;
        return;
    }
    mError.clear();
    Teardown(ApState::Disconnected);
}

void ApClient::Teardown(ApState finalState) {
    const bool wasActive = mClient != nullptr;
    if (mClient) {
        Safe([&] {
            mClient->reset();
            return true;
        });
        mClient.reset();
    }
    mTeardownPending = false;
    mState = finalState;
    if (wasActive && mBridge.onDisconnected) {
        mBridge.onDisconnected();
    }
}

void ApClient::Fail(const std::string& message) {
    mError = message;
    mState = ApState::Failed;
    AddConsoleMessage(message, ApTextColor::Error);
    SPDLOG_ERROR("[Archipelia] {}", message);
    if (mInPoll) {
        mTeardownPending = true; // the client must not be destroyed from inside its own callback
    } else {
        Teardown(ApState::Failed);
    }
}

void ApClient::Poll() {
    if (!mClient) {
        return;
    }
    mInPoll = true;
    try {
        mClient->poll();
    } catch (const std::exception& e) {
        Fail(std::string("Connection error: ") + e.what());
    }
    mInPoll = false;
    if (mTeardownPending) {
        Teardown(mState == ApState::Failed ? ApState::Failed : ApState::Disconnected);
    }
}

void ApClient::ResetSnapshot() {
    mSnapshot = ApSnapshot{};
    mLocationIds.clear();
    mGroupsReceived = false;
    mHints.clear();
    mHintsSerial++;
}

std::list<std::string> ApClient::BuildTags() const {
    std::list<std::string> tags;
    if (mDeathLink) {
        tags.emplace_back("DeathLink");
    }
    return tags;
}

std::string ApClient::HintsKey() const {
    return "_read_hints_" + std::to_string(mSnapshot.team) + "_" + std::to_string(mSnapshot.slot);
}

// ---------------------------------------------------------------------------------------------------------------------
// Queries
// ---------------------------------------------------------------------------------------------------------------------

std::string ApClient::GetPlayerAlias(int slot) const {
    if (slot == 0) {
        return "Server";
    }
    for (const ApPlayer& player : mSnapshot.players) {
        if (player.slot == slot) {
            return player.alias;
        }
    }
    return "Unknown";
}

int ApClient::GetHintPoints() const {
    return mClient ? mClient->get_hint_points() : 0;
}

int ApClient::GetHintCostPoints() const {
    return mClient ? mClient->get_hint_cost_points() : 0;
}

int64_t ApClient::GetLocationId(const std::string& locationName) const {
    const auto it = mLocationIds.find(locationName);
    return it == mLocationIds.end() ? -1 : it->second;
}

// ---------------------------------------------------------------------------------------------------------------------
// Game -> server
// ---------------------------------------------------------------------------------------------------------------------

bool ApClient::SendLocationChecks(const std::vector<std::string>& locationNames) {
    if (!mClient || !IsSlotConnected()) {
        return false;
    }
    std::list<int64_t> ids;
    for (const std::string& name : locationNames) {
        const int64_t id = GetLocationId(name);
        if (id < 0) {
            SPDLOG_WARN("[Archipelia] unknown location '{}', not sent", name);
        } else if (mSnapshot.missingLocations.count(name)) {
            ids.push_back(id);
            mSnapshot.missingLocations.erase(name);
            mSnapshot.checkedLocations.insert(name);
        }
    }
    if (ids.empty()) {
        return true;
    }
    return Safe([&] { return mClient->LocationChecks(ids); });
}

bool ApClient::SendGoal() {
    if (!mClient || !IsSlotConnected()) {
        return false;
    }
    if (mGoalSent) {
        return true;
    }
    mGoalSent = Safe([&] { return mClient->StatusUpdate(APClient::ClientStatus::GOAL); });
    return mGoalSent;
}

bool ApClient::Say(const std::string& text) {
    return mClient && Safe([&] { return mClient->Say(text); });
}

bool ApClient::Sync() {
    return mClient && IsSlotConnected() && Safe([&] { return mClient->Sync(); });
}

bool ApClient::CreateHints(const std::vector<int64_t>& locationIds, int player) {
    if (!mClient || !IsSlotConnected() || locationIds.empty()) {
        return false;
    }
    const std::list<int64_t> ids(locationIds.begin(), locationIds.end());
    return Safe([&] { return mClient->CreateHints(ids, player); });
}

bool ApClient::UpdateHint(int findingPlayer, int64_t locationId, ApHintStatus status) {
    const auto hintStatus = static_cast<APClient::HintStatus>(status);
    return mClient && IsSlotConnected() &&
           Safe([&] { return mClient->UpdateHint(findingPlayer, locationId, hintStatus); });
}

bool ApClient::SetDataStorage(const std::string& key, const nlohmann::json& value) {
    if (!mClient || !IsSlotConnected()) {
        return false;
    }
    const std::string fullKey =
        "oot_soh_" + key + "_" + std::to_string(mSnapshot.team) + "_" + std::to_string(mSnapshot.slot);
    std::list<APClient::DataStorageOperation> operations;
    operations.push_back({ "replace", value });
    return Safe([&] { return mClient->Set(fullKey, nlohmann::json(), false, operations); });
}

void ApClient::SetDeathLink(bool enabled) {
    mDeathLink = enabled;
    if (mClient && IsSlotConnected()) {
        Safe([&] { return mClient->ConnectUpdate(false, 0, true, BuildTags()); });
    }
}

bool ApClient::SendDeathLink(const std::string& cause) {
    if (!mClient || !mDeathLink || !IsSlotConnected()) {
        return false;
    }
    const int64_t now = NowMs();
    if (now - mLastDeathMs < kDeathEchoWindowMs) {
        return false;
    }
    mLastDeathMs = now;
    const nlohmann::json data{ { "time", mClient->get_server_time() }, { "cause", cause }, { "source", mSlotName } };
    AddConsoleMessage("Died, sending DeathLink.");
    return Safe([&] { return mClient->Bounce(data, {}, {}, { "DeathLink" }); });
}

// ---------------------------------------------------------------------------------------------------------------------
// Console
// ---------------------------------------------------------------------------------------------------------------------

void ApClient::PushConsole(ApConsoleLine&& line) {
    line.id = ++mConsoleSerial;
    mConsole.push_back(std::move(line));
    while (mConsole.size() > kConsoleCapacity) {
        mConsole.pop_front();
    }
}

void ApClient::AddConsoleMessage(const std::string& text, ApTextColor color) {
    ApConsoleLine line;
    line.concernsUs = true;
    line.nodes.push_back({ text, color });
    PushConsole(std::move(line));
}

void ApClient::ClearConsole() {
    mConsole.clear();
}

// ---------------------------------------------------------------------------------------------------------------------
// Frame pump
// ---------------------------------------------------------------------------------------------------------------------

static void RegisterApClientPump() {
    COND_HOOK(OnGameFrameUpdate, true, []() { ApClient::GetInstance().Poll(); });
}

static RegisterShipInitFunc sRegisterApClientPump(RegisterApClientPump);

} // namespace Archipelia
