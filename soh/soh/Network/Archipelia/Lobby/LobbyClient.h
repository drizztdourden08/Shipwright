#pragma once

// The lobby client: LobbyTransport (io thread) + LobbySession (pure state machine). The io thread only queues what
// happened (opened, a text frame, closed). Pump() runs on the game thread, feeds the queue to the session one event
// at a time and carries out the effects. The member token and the lobby code are never logged, and the frames are not
// logged at all.

#ifdef __cplusplus

#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "LobbySession.h"
#include "LobbyTransport.h"
#include "LobbyUploads.h"

namespace Archipelia::Lobby {

class LobbyClient {
  public:
    struct Config {
        std::string address;                  // host[:port], ws://... or wss://...
        std::shared_ptr<const HelloData> plan; // must have passed ValidateHello
        std::vector<UploadFile> files;        // every file the plan declares (world, YAML)
        bool preflight = true;                // lobby.info before hello on a fresh join
        std::string caFile;                   // PEM bundle for CA-signed servers, empty = system default paths
        std::string pinnedFingerprint;        // SHA-256 hex of a certificate to trust, empty = trust on first use
        std::string resumeToken;              // secret: a saved member token, sent as hello.resume (skips lobby.info)
        std::string resumeMemberId;           // the member id that went with resumeToken
    };

    LobbyClient() = default;
    ~LobbyClient();
    LobbyClient(const LobbyClient&) = delete;
    LobbyClient& operator=(const LobbyClient&) = delete;

    // Game thread from here on. Start replaces a running session.
    void Start(Config config);
    // Drains the io events and runs the session. Cheap when nothing happened: call it every frame.
    void Pump();
    // Sends `leave`, drops the token and closes.
    void Leave();

    LobbyView View() const;
    // The room to join, once per RoomReady effect (lobby.started, or room.status with a new address).
    std::optional<StartedRoom> TakeRoom();
    // The certificate fingerprint seen on the TLS connection, to remember as the pin (empty for ws://).
    std::string Fingerprint() const;
    bool LoopbackLobby() const { return mLoopback; }
    // The member token to save for resuming (secret: never log or show). Empty before welcome and after leaving.
    std::string Token() const { return mState.token; }
    // True once the token is dead or was dropped by leaving: the owner must delete its saved copy.
    bool ForgetToken() const { return mState.forgetToken; }
    // Bytes of the file in flight that were handed to the socket.
    int64_t UploadSentBytes() const { return mSentBytes.load(); }

  private:
    struct Event {
        enum class Kind { Open, Text, Closed };
        Kind kind = Kind::Open;
        uint64_t generation = 0;
        std::string text;
        TransportClose close;
    };

    void Push(Event event);
    void OpenConnection();
    void Handle(const Event& event);
    void Apply(Step step);
    void StartStream(const std::string& sha256, int64_t offset);
    void CancelStream();

    // game thread
    LobbyState mState;
    Config mConfig;
    std::map<std::string, UploadFile> mFiles;
    std::string mPin;
    bool mLoopback = false;
    uint64_t mWanted = 0; // the generation of the connection we listen to
    bool mReconnectPending = false;
    std::chrono::steady_clock::time_point mReconnectAt;
    std::deque<StartedRoom> mRooms;
    std::shared_ptr<std::atomic<bool>> mStreamCancel;

    // shared with the io thread
    std::mutex mMutex;
    std::deque<Event> mQueue;
    std::atomic<uint64_t> mIoGeneration{ 0 }; // written on the io thread (ordered before the Connect that follows)
    std::atomic<int64_t> mSentBytes{ 0 };

    std::unique_ptr<LobbyTransport> mTransport; // last: destroyed first, which joins the io thread
};

} // namespace Archipelia::Lobby

#endif // __cplusplus
