#include "LobbyClient.h"

#include <functional>
#include <utility>

namespace Archipelia::Lobby {

namespace {

constexpr size_t kSendHighWater = 4 * 1024 * 1024; // pause the upload while this much waits in the socket
constexpr int kSendRetryMs = 5;

// Sends the chunks of one file on the io thread, one per turn of the loop so pings and other frames get through.
struct Streamer : std::enable_shared_from_this<Streamer> {
    LobbyTransport* transport;
    ChunkCursor cursor;
    std::shared_ptr<std::atomic<bool>> cancelled;
    std::atomic<int64_t>* sent;

    Streamer(LobbyTransport* t, ChunkCursor c, std::shared_ptr<std::atomic<bool>> stop, std::atomic<int64_t>* counter)
        : transport(t), cursor(std::move(c)), cancelled(std::move(stop)), sent(counter) {}

    void Run() {
        if (cancelled->load() || cursor.Done()) {
            return;
        }
        auto self = shared_from_this();
        if (transport->Buffered() > kSendHighWater) {
            transport->PostAfter(kSendRetryMs, [self] { self->Run(); });
            return;
        }
        transport->Send(cursor.Next().dump());
        sent->store(cursor.Offset());
        transport->Post([self] { self->Run(); });
    }
};

} // namespace

LobbyClient::~LobbyClient() {
    CancelStream();
    mTransport.reset();
}

void LobbyClient::Push(Event event) {
    event.generation = mIoGeneration.load();
    std::lock_guard<std::mutex> lock(mMutex);
    mQueue.push_back(std::move(event));
}

void LobbyClient::Start(Config config) {
    CancelStream();
    mTransport.reset();
    {
        std::lock_guard<std::mutex> lock(mMutex);
        mQueue.clear();
    }
    mConfig = std::move(config);
    mFiles.clear();
    for (const UploadFile& file : mConfig.files) {
        mFiles[file.sha256] = file;
    }
    mPin = mConfig.pinnedFingerprint;
    const std::optional<LobbyAddress> address = ParseLobbyAddress(mConfig.address);
    mLoopback = address && IsLoopbackHost(address->host);
    mReconnectPending = false;
    mRooms.clear();
    mSentBytes = 0;
    mState = NewSession(mConfig.plan, mConfig.preflight);
    mState.token = mConfig.resumeToken; // a saved seat: OnConnected sends hello with it instead of lobby.info
    mState.memberId = mConfig.resumeMemberId;

    TransportEvents events;
    events.onOpen = [this] {
        Event e;
        e.kind = Event::Kind::Open;
        Push(std::move(e));
    };
    events.onText = [this](const std::string& text) {
        Event e;
        e.kind = Event::Kind::Text;
        e.text = text;
        Push(std::move(e));
    };
    events.onClosed = [this](const TransportClose& info) {
        Event e;
        e.kind = Event::Kind::Closed;
        e.close = info;
        Push(std::move(e));
    };
    mTransport = std::make_unique<LobbyTransport>(std::move(events), mConfig.caFile);
    OpenConnection();
}

void LobbyClient::OpenConnection() {
    if (!mTransport) {
        return;
    }
    CancelStream();
    mWanted += 1;
    const uint64_t wanted = mWanted;
    mTransport->Post([this, wanted] { mIoGeneration.store(wanted); }); // runs before the Connect below on the io thread
    mTransport->Connect(mConfig.address, mPin);
}

void LobbyClient::Pump() {
    std::deque<Event> events;
    {
        std::lock_guard<std::mutex> lock(mMutex);
        events.swap(mQueue);
    }
    for (const Event& event : events) {
        if (event.generation == mWanted) {
            Handle(event);
        }
    }
    if (mReconnectPending && std::chrono::steady_clock::now() >= mReconnectAt) {
        mReconnectPending = false;
        OpenConnection();
    }
}

void LobbyClient::Handle(const Event& event) {
    switch (event.kind) {
        case Event::Kind::Open:
            if (mPin.empty() && mTransport) {
                mPin = mTransport->Fingerprint(); // trust on first use: later reconnects must see the same certificate
            }
            Apply(OnConnected(mState));
            break;
        case Event::Kind::Text: {
            const ParseOutcome parsed = ParseServerMessage(event.text);
            if (parsed.kind == ParseOutcome::Kind::Message) {
                Apply(Reduce(mState, parsed.message));
            } else if (parsed.kind == ParseOutcome::Kind::Invalid) {
                Apply(OnBadFrame(mState, parsed.problem));
            }
            break;
        }
        case Event::Kind::Closed:
            CancelStream();
            if (!event.close.certRejected.empty()) {
                Problem problem;
                problem.code = "tls-certificate-rejected";
                problem.message = event.close.certRejected;
                Apply(Abort(mState, std::move(problem)));
            } else {
                Apply(OnClosed(mState, event.close.code, event.close.opened));
            }
            break;
    }
}

void LobbyClient::Apply(Step step) {
    mState = std::move(step.state);
    for (const Effect& effect : step.effects) {
        switch (effect.kind) {
            case Effect::Kind::Send:
                if (mTransport) {
                    mTransport->Send(effect.frame.dump());
                }
                break;
            case Effect::Kind::StreamUpload:
                StartStream(effect.sha256, effect.offset);
                break;
            case Effect::Kind::ReconnectIn:
                mReconnectPending = true;
                mReconnectAt = std::chrono::steady_clock::now() + std::chrono::seconds(effect.delaySec);
                break;
            case Effect::Kind::Close:
                CancelStream();
                mReconnectPending = false;
                if (mTransport) {
                    mTransport->Close();
                }
                break;
            case Effect::Kind::RoomReady:
                if (mState.room) {
                    mRooms.push_back(*mState.room);
                }
                break;
        }
    }
}

void LobbyClient::StartStream(const std::string& sha256, int64_t offset) {
    const auto file = mFiles.find(sha256);
    if (file == mFiles.end() || !mTransport) {
        return;
    }
    const std::optional<int64_t> from = ResumeOffset(file->second, offset);
    if (!from) {
        return;
    }
    CancelStream();
    mStreamCancel = std::make_shared<std::atomic<bool>>(false);
    mSentBytes = *from;
    const int64_t chunk = mState.limits.chunkBytes > 0 ? mState.limits.chunkBytes : Limits().chunkBytes;
    auto streamer =
        std::make_shared<Streamer>(mTransport.get(), ChunkCursor(file->second, *from, chunk), mStreamCancel, &mSentBytes);
    mTransport->Post([streamer] { streamer->Run(); });
}

void LobbyClient::CancelStream() {
    if (mStreamCancel) {
        mStreamCancel->store(true);
        mStreamCancel.reset();
    }
}

void LobbyClient::Leave() {
    Apply(Lobby::Leave(mState)); // the free function, not this member
}

LobbyView LobbyClient::View() const {
    return ViewOf(mState);
}

std::optional<StartedRoom> LobbyClient::TakeRoom() {
    if (mRooms.empty()) {
        return std::nullopt;
    }
    StartedRoom room = std::move(mRooms.front());
    mRooms.pop_front();
    return room;
}

std::string LobbyClient::Fingerprint() const {
    return mTransport ? mTransport->Fingerprint() : std::string();
}

} // namespace Archipelia::Lobby
