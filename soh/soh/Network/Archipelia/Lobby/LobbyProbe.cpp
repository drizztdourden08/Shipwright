#include "LobbyProbe.h"

#include <chrono>
#include <mutex>
#include <utility>

#include "LobbyTransport.h"

namespace Archipelia::Lobby {

using Clock = std::chrono::steady_clock;

struct LobbyProbe::Impl {
    std::mutex mutex;
    ProbeResult result;
    bool browse = false;
    nlohmann::json question;
    Clock::time_point started;
    std::unique_ptr<LobbyTransport> transport; // last: destroyed first, which joins the io thread

    void Finish(ProbeResult next) {
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (result.state != ProbeResult::State::Running) {
                return;
            }
            result = std::move(next);
        }
        if (transport) {
            transport->Close();
        }
    }

    void Fail(const std::string& code, const std::string& message, const std::string& field = std::string()) {
        ProbeResult next;
        next.state = ProbeResult::State::Failed;
        next.failure.code = code;
        next.failure.message = message;
        next.failure.field = field;
        Finish(std::move(next));
    }

    void Text(const std::string& text) {
        ProbeOutcome outcome = ParseProbeFrame(text);
        ProbeResult next;
        switch (outcome.kind) {
            case ProbeOutcome::Kind::Browse:
            case ProbeOutcome::Kind::Info:
                next.state = ProbeResult::State::Done;
                next.answer = std::move(outcome);
                Finish(std::move(next));
                return;
            case ProbeOutcome::Kind::Error:
                // A server older than 1.5.0 does not know lobby.browse: bad-message, fatal, close 4400.
                if (browse && outcome.error.code == "bad-message") {
                    Fail("browse-unsupported", outcome.error.message);
                } else {
                    Fail(outcome.error.code, outcome.error.message, outcome.error.field);
                }
                return;
            case ProbeOutcome::Kind::Invalid:
                Fail("bad-frame", "The server sent a message this client could not read (" + outcome.problem + ").");
                return;
            case ProbeOutcome::Kind::Ignored:
                return; // something else before the answer
        }
    }

    void Closed(const TransportClose& info) {
        if (!info.certRejected.empty()) {
            Fail("tls-certificate-rejected", info.certRejected);
        } else if (browse && info.code == 4400) {
            Fail("browse-unsupported", "This server does not know lobby.browse.");
        } else if (info.opened) {
            Fail("closed-early", "The server closed the connection before it answered.");
        } else {
            Fail("connection-failed", "Could not connect to the lobby server.");
        }
    }
};

LobbyProbe::LobbyProbe() : mImpl(std::make_unique<Impl>()) {}
LobbyProbe::~LobbyProbe() = default;

void LobbyProbe::Begin(const std::string& address, nlohmann::json question, bool browse, const std::string& caFile) {
    Impl* impl = mImpl.get();
    impl->browse = browse;
    impl->question = std::move(question);
    impl->started = Clock::now();
    TransportEvents events;
    events.onOpen = [impl] {
        if (impl->transport) {
            impl->transport->Send(impl->question.dump());
        }
    };
    events.onText = [impl](const std::string& text) { impl->Text(text); };
    events.onClosed = [impl](const TransportClose& info) { impl->Closed(info); };
    impl->transport = std::make_unique<LobbyTransport>(std::move(events), caFile);
    impl->transport->Connect(address, std::string());
}

std::unique_ptr<LobbyProbe> LobbyProbe::Browse(const std::string& address, const std::string& caFile) {
    std::unique_ptr<LobbyProbe> probe(new LobbyProbe());
    probe->Begin(address, EncodeLobbyBrowse(1), true, caFile);
    return probe;
}

std::unique_ptr<LobbyProbe> LobbyProbe::Info(const std::string& address, const LobbyRef& lobby,
                                             const std::string& caFile) {
    std::unique_ptr<LobbyProbe> probe(new LobbyProbe());
    probe->Begin(address, EncodeLobbyInfo(lobby, 1), false, caFile);
    return probe;
}

ProbeResult LobbyProbe::Result() {
    Impl& d = *mImpl;
    {
        std::lock_guard<std::mutex> lock(d.mutex);
        if (d.result.state != ProbeResult::State::Running) {
            return d.result;
        }
    }
    if (Clock::now() - d.started >= std::chrono::milliseconds(kTimeoutMs)) {
        d.Fail("probe-timeout", "The server did not answer in time.");
    }
    std::lock_guard<std::mutex> lock(d.mutex);
    return d.result;
}

} // namespace Archipelia::Lobby
