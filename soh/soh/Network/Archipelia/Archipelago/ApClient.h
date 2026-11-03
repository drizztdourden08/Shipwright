#pragma once

// Archipelia: Archipelago client core for the server mode. Wraps black-sliver/apclientpp (MIT). The protocol flow
// (ConnectSlot flags 0b101, _read_hints_<team>_<slot>, oot_soh_<key>_<team>_<slot> data storage, DeathLink bounce)
// follows jeromkiller/Shipwright_archipellago (Harkipellago), used as a behaviour reference only. No code is copied
// from it, because that branch carries no licence (docs/archipelia/LICENSING.md, risk 2).
//
// The client never changes game state. It stores what the server sends (ApSnapshot, console, hints) and reports
// events through ApBridgeCallbacks. This header does not include apclient.hpp, so it is cheap to include.

#ifdef __cplusplus

#include <cstdint>
#include <deque>
#include <list>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "ApInterfaces.h"

class APClient; // apclientpp, only included by ApClient.cpp, ApClientHandlers.cpp and ApClientInitData.cpp
class APDataPackageStore;

namespace Archipelia {

class ApClient {
  public:
    static ApClient& GetInstance();
    ~ApClient();

    // Registers the game callbacks (see ApBridgeCallbacks). Call once at init; replaces the previous set.
    void SetBridge(const ApBridgeCallbacks& bridge);
    const ApBridgeCallbacks& GetBridge() const { return mBridge; } // Archipelia autotest: Autotest/ wraps a callback

    // Starts a connection. uri is "host:port", "ws://host:port" or "wss://host:port" (a bare host tries wss, then ws).
    // Replaces a running connection. Returns false when the arguments are unusable or when called from inside a
    // callback; GetError() says why and the state is unchanged.
    bool Connect(const std::string& uri, const std::string& slotName, const std::string& password);
    // Tears the connection down (deferred when called from inside a callback). The snapshot is kept.
    void Disconnect();
    // Pumps the socket. Called once per frame from the OnGameFrameUpdate hook; also usable from a debug call.
    void Poll();

    // Status
    ApState GetState() const { return mState; }
    const std::string& GetError() const { return mError; }
    bool IsSlotConnected() const { return mState == ApState::SlotConnected || mState == ApState::Ready; }
    bool IsSnapshotReady() const { return mSnapshot.ready; }
    const ApSnapshot& GetSnapshot() const { return mSnapshot; }
    int GetTeam() const { return mSnapshot.team; }
    int GetSlot() const { return mSnapshot.slot; }
    std::string GetPlayerAlias(int slot) const; // "Server" for 0, "Unknown" when not in the room
    int GetHintPoints() const;
    int GetHintCostPoints() const;

    // Game -> server. All return false when the slot is not connected. Location checks are then remembered by
    // apclientpp and sent on the next connect.
    bool SendLocationChecks(const std::vector<std::string>& locationNames); // skips unknown and already checked names
    bool SendGoal();                                     // StatusUpdate(GOAL), once per connect
    bool Say(const std::string& text);                   // chat or !command
    bool Sync();                                         // asks the server to resend all ReceivedItems
    int64_t GetLocationId(const std::string& locationName) const; // -1 when unknown
    bool CreateHints(const std::vector<int64_t>& locationIds, int player = -1); // -1 = our own slot
    bool UpdateHint(int findingPlayer, int64_t locationId, ApHintStatus status);
    // Writes oot_soh_<key>_<team>_<slot> in the server data storage (e.g. the current scene, for trackers).
    bool SetDataStorage(const std::string& key, const nlohmann::json& value);

    // DeathLink. SetDeathLink changes the tag live (ConnectUpdate). SendDeathLink has a 10 s echo window shared with
    // received deaths, so a death caused by a DeathLink does not bounce back.
    void SetDeathLink(bool enabled);
    bool SendDeathLink(const std::string& cause);

    // Console ring buffer (newest last, capacity kConsoleCapacity). ConsoleSerial grows with every line.
    static constexpr size_t kConsoleCapacity = 500;
    const std::deque<ApConsoleLine>& GetConsole() const { return mConsole; }
    uint64_t GetConsoleSerial() const { return mConsoleSerial; }
    void AddConsoleMessage(const std::string& text, ApTextColor color = ApTextColor::Log);
    void ClearConsole();

    // Server hint list. HintsSerial grows with every update from the server.
    const std::vector<ApHint>& GetHints() const { return mHints; }
    uint64_t GetHintsSerial() const { return mHintsSerial; }

  private:
    ApClient();
    ApClient(const ApClient&) = delete;
    ApClient& operator=(const ApClient&) = delete;
    friend void RegisterApClientHandlers(ApClient& client);

    // ApClient.cpp
    void Teardown(ApState finalState);
    void Fail(const std::string& message);
    void ResetSnapshot();
    std::list<std::string> BuildTags() const;
    std::string HintsKey() const;
    int64_t NowMs() const;
    void PushConsole(ApConsoleLine&& line);
    void ConnectSlotWhenReady();

    // ApClientHandlers.cpp: server -> client logic (the apclientpp lambdas are in RegisterApClientHandlers)
    void OnSocketError(const std::string& message);
    void OnSocketDisconnected();
    void OnRoomInfo();
    void OnSlotRefused(const std::vector<std::string>& codes);
    void OnSlotConnected(const nlohmann::json& slotData);
    void OnLocationsChecked(const std::vector<std::string>& names);
    void OnBounced(const nlohmann::json& packet);
    bool CheckVersion(const nlohmann::json& slotData, std::string* error) const;

    // ApClientInitData.cpp: slot connected -> snapshot ready
    void OnRetrieved(const std::map<std::string, nlohmann::json>& keys);
    void OnScouted(std::vector<ApScout>&& scouts);
    void RequestInitData();
    void ParseStaticHints();
    void StartScouts();
    void ParseHints(const nlohmann::json& hints);

    std::unique_ptr<APDataPackageStore> mDataPackageStore; // declared before mClient: it must outlive the client
    std::unique_ptr<APClient> mClient;
    ApBridgeCallbacks mBridge;
    ApState mState = ApState::Disconnected;
    std::string mError;
    std::string mUri;
    std::string mSlotName;
    std::string mPassword;

    ApSnapshot mSnapshot;
    std::map<std::string, int64_t> mLocationIds; // our location name -> AP id (missing and checked)
    bool mGroupsReceived = false;

    std::deque<ApConsoleLine> mConsole;
    uint64_t mConsoleSerial = 0;
    std::vector<ApHint> mHints;
    uint64_t mHintsSerial = 0;

    int mRetries = 0;
    bool mInPoll = false;
    bool mTeardownPending = false;
    bool mAwaitingDataPackage = false; // RoomInfo seen, ConnectSlot waits for the data package
    int64_t mDataPackageWaitStartMs = 0;
    bool mGoalSent = false;
    bool mDeathLink = false;
    int64_t mLastDeathMs = -1000000;
};

// Installs all apclientpp callbacks on the current client (ApClientHandlers.cpp).
void RegisterApClientHandlers(ApClient& client);

} // namespace Archipelia

#endif // __cplusplus
