#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN // keep winsock.h out, asio needs winsock2.h
#endif
#endif

#include "LobbyTransport.h"

#include <websocketpp/client.hpp>
#include <websocketpp/config/asio_client.hpp>

#include <asio/steady_timer.hpp>

#include <openssl/evp.h>
#include <openssl/x509.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "LobbyMessages.h"

namespace Archipelia::Lobby {

using TlsClient = websocketpp::client<websocketpp::config::asio_tls_client>;
using PlainClient = websocketpp::client<websocketpp::config::asio_client>;

namespace {

constexpr size_t kMaxIncomingBytes = 2 * 1024 * 1024; // the server's limit after welcome is 1 MiB
constexpr long kOpenTimeoutMs = 10000;
constexpr long kCloseTimeoutMs = 3000;
constexpr uint16_t kNormalClose = 1000;

std::string Lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool SameHandle(const websocketpp::connection_hdl& a, const websocketpp::connection_hdl& b) {
    return !a.owner_before(b) && !b.owner_before(a);
}

std::string FingerprintOf(X509* cert) {
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int length = 0;
    if (cert == nullptr || X509_digest(cert, EVP_sha256(), digest, &length) != 1) {
        return {};
    }
    static const char kHex[] = "0123456789abcdef";
    std::string out;
    for (unsigned int i = 0; i < length; ++i) {
        out.push_back(kHex[digest[i] >> 4]);
        out.push_back(kHex[digest[i] & 0x0f]);
    }
    return out;
}

} // namespace

std::optional<LobbyAddress> ParseLobbyAddress(const std::string& text) {
    std::string rest = text;
    rest.erase(std::remove_if(rest.begin(), rest.end(), [](unsigned char c) { return std::isspace(c) != 0; }), rest.end());
    LobbyAddress out;
    const std::string lower = Lower(rest);
    for (const char* scheme : { "wss://", "ws://" }) {
        const std::string prefix = scheme;
        if (lower.compare(0, prefix.size(), prefix) == 0) {
            out.scheme = prefix.substr(0, prefix.size() - 3);
            rest = rest.substr(prefix.size());
            break;
        }
    }
    rest = rest.substr(0, rest.find('/'));
    std::string portText;
    if (!rest.empty() && rest.front() == '[') {
        const size_t close = rest.find(']');
        if (close == std::string::npos) {
            return std::nullopt;
        }
        out.host = rest.substr(1, close - 1);
        if (close + 1 < rest.size()) {
            if (rest[close + 1] != ':') {
                return std::nullopt;
            }
            portText = rest.substr(close + 2);
        }
    } else {
        const size_t colon = rest.find(':');
        out.host = rest.substr(0, colon);
        if (colon != std::string::npos) {
            portText = rest.substr(colon + 1);
        }
    }
    out.port = kDefaultPort;
    if (!portText.empty()) {
        if (portText.size() > 5 || !std::all_of(portText.begin(), portText.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) {
            return std::nullopt;
        }
        out.port = std::stoi(portText);
    }
    if (out.host.empty() || out.port < 1 || out.port > 65535) {
        return std::nullopt;
    }
    return out;
}

bool IsLoopbackHost(const std::string& host) {
    const std::string h = Lower(host);
    return h == "localhost" || h == "::1" || h.rfind("127.", 0) == 0;
}

// ---------------------------------------------------------------------------------------------------------------------

struct LobbyTransport::Impl {
    TransportEvents events;
    std::string caFile;

    asio::io_context io;
    asio::executor_work_guard<asio::io_context::executor_type> work{ asio::make_work_guard(io) };
    TlsClient tls;
    PlainClient plain;
    std::thread thread;

    // The connection in progress. Only the io thread touches these.
    std::vector<LobbyAddress> candidates;
    size_t nextCandidate = 0;
    std::string currentHost;
    std::string pin;
    websocketpp::connection_hdl current;
    bool currentIsTls = false;
    bool opened = false;
    bool chainOk = true;
    std::string seenFingerprint;
    std::string rejected;
    std::function<void(const std::string&)> sendNow;
    std::function<void(uint16_t)> closeNow;
    std::function<size_t()> bufferedNow;

    mutable std::mutex fingerprintMutex;
    std::string lastFingerprint;

    Impl(TransportEvents e, std::string ca) : events(std::move(e)), caFile(std::move(ca)) {
        SetUpTls();
        Wire(tls);
        Wire(plain);
        thread = std::thread([this] {
            for (;;) {
                try {
                    io.run();
                    return;
                } catch (...) {
                    // a handler threw: keep serving the loop, the connection will report its own failure
                }
            }
        });
    }

    ~Impl() {
        io.stop();
        if (thread.joinable()) {
            thread.join();
        }
    }

    // The certificate decision is taken in OnOpen: the verify callback only records what it saw.
    bool OnVerify(bool preverified, asio::ssl::verify_context& vc) {
        asio::ssl::host_name_verification hostCheck(currentHost);
        if (!hostCheck(preverified, vc)) {
            chainOk = false;
        }
        X509_STORE_CTX* store = vc.native_handle();
        if (X509_STORE_CTX_get_error_depth(store) == 0) {
            seenFingerprint = FingerprintOf(X509_STORE_CTX_get_current_cert(store));
        }
        return true;
    }

    void SetUpTls() {
        tls.set_tls_init_handler([this](websocketpp::connection_hdl) {
            auto ctx = std::make_shared<asio::ssl::context>(asio::ssl::context::tls_client);
            asio::error_code ec;
            ctx->set_options(asio::ssl::context::default_workarounds | asio::ssl::context::no_sslv2 |
                                 asio::ssl::context::no_sslv3,
                             ec);
            if (caFile.empty()) {
                ctx->set_default_verify_paths(ec);
            } else {
                ctx->load_verify_file(caFile, ec);
            }
            ctx->set_verify_mode(asio::ssl::verify_peer, ec);
            ctx->set_verify_callback(
                [this](bool preverified, asio::ssl::verify_context& vc) { return OnVerify(preverified, vc); });
            return ctx;
        });
    }

    template <typename Client> void Wire(Client& client) {
        client.clear_access_channels(websocketpp::log::alevel::all);
        client.clear_error_channels(websocketpp::log::elevel::all);
        client.init_asio(&io);
        client.set_max_message_size(kMaxIncomingBytes);
        client.set_open_handshake_timeout(kOpenTimeoutMs);
        client.set_close_handshake_timeout(kCloseTimeoutMs);
        client.set_open_handler([this](websocketpp::connection_hdl h) { OnOpen(h); });
        client.set_fail_handler([this](websocketpp::connection_hdl h) { OnFail(h); });
        client.set_close_handler([this, &client](websocketpp::connection_hdl h) {
            if (!SameHandle(h, current)) {
                return;
            }
            const auto con = client.get_con_from_hdl(h);
            Finish(con->get_remote_close_code());
        });
        client.set_message_handler([this](websocketpp::connection_hdl h, typename Client::message_ptr m) {
            if (SameHandle(h, current) && opened && m->get_opcode() == websocketpp::frame::opcode::text) {
                events.onText(m->get_payload());
            }
        });
    }

    template <typename Client> void Attach(Client& client, const std::string& uri) {
        websocketpp::lib::error_code ec;
        auto con = client.get_connection(uri, ec);
        if (ec) {
            Finish(0);
            return;
        }
        current = con->get_handle();
        sendNow = [con](const std::string& text) {
            websocketpp::lib::error_code e = con->send(text, websocketpp::frame::opcode::text);
            (void)e; // a failed send surfaces as a close, which the client already handles
        };
        closeNow = [con](uint16_t code) {
            websocketpp::lib::error_code e;
            con->close(code, "", e);
        };
        bufferedNow = [con] { return con->get_buffered_amount(); };
        client.connect(con);
    }

    // Starts the next address of the list: wss first, ws only when TLS did not come up.
    void StartAttempt() {
        if (nextCandidate >= candidates.size()) {
            Finish(0);
            return;
        }
        const LobbyAddress a = candidates[nextCandidate++];
        currentHost = a.host;
        chainOk = true;
        seenFingerprint.clear();
        rejected.clear();
        opened = false;
        currentIsTls = a.scheme == "wss";
        const std::string host = a.host.find(':') != std::string::npos ? "[" + a.host + "]" : a.host;
        const std::string uri = a.scheme + "://" + host + ":" + std::to_string(a.port) + kLobbyPath;
        if (currentIsTls) {
            Attach(tls, uri);
        } else {
            Attach(plain, uri);
        }
    }

    void OnOpen(const websocketpp::connection_hdl& h) {
        if (!SameHandle(h, current)) {
            return;
        }
        if (currentIsTls) {
            {
                std::lock_guard<std::mutex> lock(fingerprintMutex);
                lastFingerprint = seenFingerprint;
            }
            const bool trusted = chainOk || (!pin.empty() && pin == seenFingerprint) ||
                                 (pin.empty() && !seenFingerprint.empty());
            if (!trusted) {
                rejected = pin.empty() ? "The server's certificate is not trusted."
                                       : "The server's certificate changed since it was first trusted.";
                closeNow(kNormalClose);
                return;
            }
        }
        opened = true;
        events.onOpen();
    }

    void OnFail(const websocketpp::connection_hdl& h) {
        if (!SameHandle(h, current)) {
            return;
        }
        if (currentIsTls && rejected.empty() && nextCandidate < candidates.size()) {
            StartAttempt(); // the TLS connection could not be made: try ws://
            return;
        }
        Finish(0);
    }

    void Finish(int code) {
        TransportClose info;
        info.code = code == websocketpp::close::status::no_status ? 0 : code;
        info.opened = opened;
        info.certRejected = rejected;
        current = websocketpp::connection_hdl();
        sendNow = nullptr;
        closeNow = nullptr;
        bufferedNow = nullptr;
        opened = false;
        events.onClosed(info);
    }

    void Open(const std::string& address, const std::string& pinned) {
        if (closeNow) {
            closeNow(kNormalClose);
        }
        current = websocketpp::connection_hdl(); // late events of the old connection are ignored
        opened = false;
        pin = Lower(pinned);
        candidates.clear();
        nextCandidate = 0;
        const std::optional<LobbyAddress> parsed = ParseLobbyAddress(address);
        if (!parsed) {
            Finish(0);
            return;
        }
        if (parsed->scheme.empty()) {
            candidates.push_back({ "wss", parsed->host, parsed->port });
            candidates.push_back({ "ws", parsed->host, parsed->port });
        } else {
            candidates.push_back(*parsed);
        }
        StartAttempt();
    }
};

LobbyTransport::LobbyTransport(TransportEvents events, std::string caFile)
    : mImpl(std::make_unique<Impl>(std::move(events), std::move(caFile))) {}

LobbyTransport::~LobbyTransport() = default;

void LobbyTransport::Connect(const std::string& address, const std::string& pinnedFingerprint) {
    Impl* impl = mImpl.get();
    asio::post(impl->io, [impl, address, pinnedFingerprint] { impl->Open(address, pinnedFingerprint); });
}

void LobbyTransport::Send(std::string text) {
    Impl* impl = mImpl.get();
    asio::post(impl->io, [impl, text = std::move(text)] {
        if (impl->sendNow && impl->opened) {
            impl->sendNow(text);
        }
    });
}

void LobbyTransport::Close() {
    Impl* impl = mImpl.get();
    asio::post(impl->io, [impl] {
        if (impl->closeNow) {
            impl->closeNow(kNormalClose);
        }
    });
}

void LobbyTransport::Post(std::function<void()> fn) {
    asio::post(mImpl->io, std::move(fn));
}

void LobbyTransport::PostAfter(int milliseconds, std::function<void()> fn) {
    auto timer = std::make_shared<asio::steady_timer>(mImpl->io, std::chrono::milliseconds(milliseconds));
    timer->async_wait([timer, fn = std::move(fn)](const asio::error_code& ec) {
        if (!ec) {
            fn();
        }
    });
}

size_t LobbyTransport::Buffered() const {
    return mImpl->bufferedNow ? mImpl->bufferedNow() : 0;
}

std::string LobbyTransport::Fingerprint() const {
    std::lock_guard<std::mutex> lock(mImpl->fingerprintMutex);
    return mImpl->lastFingerprint;
}

} // namespace Archipelia::Lobby
