// Feeds the fixtures of the lobby-protocol package (fixtures/*.jsonl) through LobbySession and checks, for each
// scenario that applies to a joining client, that
//   - every frame the fixture expects from the client (c2s) is the next frame the session asks to send (type, seq,
//     and for hello whether it resumes), with upload.chunk lines matched by the StreamUpload effect, and
//   - the phase after the whole transcript, and for approval-join after each server message, is the expected one.
// Only LobbyMessages, LobbyParse and the LobbySession files are linked: no OpenSSL, no websocketpp, no game code.
//
// How the fixture lines are read (README, "Fixture format"):
//   - c2s lines are what the client sends. Most are frames the session emits by itself (lobby.info, hello, ready,
//     upload.*). A c2s `leave` that no rule of the session produced is a scripted player action ("the player leaves"
//     after lobby.started, after a server fault, ...): the test then calls Leave(), as RotP's tests call
//     session.leave(), and the frame it emits must be `leave`.
//   - host lines are the host acting through the admin API; the session sees only the server messages that follow.
//   - repeat blocks (lobby-info-rate-limit: 30 lobby.info requests) load-test the SERVER's per-address limiter. A
//     joining client sends lobby.info once per connection, so the block is dropped (line numbers keep counting it)
//     and the tail, lobby.info then the fatal rate-limited error then close 4429, is played.
//
// Skipped fixtures (see SkipReason; the list is printed with the reason). They need something this client does not
// do or does not have: it claims only `slots.yaml` and `worlds.upload` and sends only lobby.info, hello, ready, leave
// and upload.begin/chunk. So skipped are the transcripts that
//   - send other c2s messages (slots.set, file.get, ...: capabilities this client does not claim),
//   - are server-side checks (raw or binary frames, deliberately invalid messages),
//   - use a file the test plan lacks (an unlisted world $U/$UY, an oversize $BIG, an undeclared $MISSING, a second
//     YAML $Y2).
//
//   lobby_session_test <fixtures dir>        exit code 0 = all pass (skips are listed, not failures)

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "soh/Network/Archipelia/Lobby/LobbyBeacon.h"
#include "soh/Network/Archipelia/Lobby/LobbySession.h"

using json = nlohmann::json;
using namespace Archipelia::Lobby;
namespace fs = std::filesystem;

namespace {

const std::string kW(64, 'a');
const std::string kY(64, 'b');
const std::string kToken(43, 'T');
const std::string kJoin(43, 'J'); // a join token, as the browse fixtures' $join stands for

// A plan that joins by code, or by join token when `joinToken` is given (then there is no code), and asks for `seat`.
std::shared_ptr<const HelloData> MakePlan(const std::string& joinToken = std::string(),
                                          const std::string& seat = std::string()) {
    auto plan = std::make_shared<HelloData>();
    plan->lobbyCode = joinToken.empty() ? "K7QM-4XT2" : "";
    plan->joinToken = joinToken;
    plan->seat = seat;
    plan->client = { "relic-of-the-past", "Relic of the Past", "0.22.0", "c44b2c1", "windows", "x64", "" };
    plan->displayName = "Link";
    plan->archipelagoVersion = "0.6.8";
    plan->capabilities = { "slots.yaml", "worlds.upload" };
    WorldEntry world;
    world.game = "Relic of the Past";
    world.module = "relic_of_the_past";
    world.worldVersion = "0.1.0";
    world.sha256 = kW;
    world.size = 812345;
    plan->worlds.push_back(world);
    plan->slots.push_back({ "Link", "Relic of the Past", kY, 4210 });
    return plan;
}

// Fixture placeholders in a server message become sample values; { "$has": X } in a list becomes X.
json Resolve(const json& value) {
    if (value.is_string()) {
        const std::string text = value.get<std::string>();
        if (text.empty() || text[0] != '$') {
            return value;
        }
        static const std::map<std::string, json> samples = {
            { "$W", kW },           { "$Y", kY },        { "$member", "m_2" }, { "$token", kToken }, { "$join", kJoin },
            { "$any_str", "x" },    { "$any_tls", "auto" }, { "$any_int", 1 }, { "$any_num", 0.5 },
        };
        const auto found = samples.find(text);
        return found == samples.end() ? value : found->second;
    }
    if (value.is_array()) {
        json out = json::array();
        for (const json& item : value) {
            out.push_back(item.is_object() && item.contains("$has") ? Resolve(item.at("$has")) : Resolve(item));
        }
        return out;
    }
    if (value.is_object()) {
        json out = json::object();
        for (const auto& [key, item] : value.items()) {
            out[key] = Resolve(item);
        }
        return out;
    }
    return value;
}

std::vector<json> LoadLines(const fs::path& path) {
    std::vector<json> lines;
    int lineNo = 0;
    std::ifstream file(path);
    std::string text;
    while (std::getline(file, text)) {
        if (text.empty()) {
            continue;
        }
        json line = json::parse(text);
        if (line.value("dir", "") == "repeat") {
            // Server load test (see the header): not played, but the lines still count for the numbering.
            lineNo += line.value("times", 1) * static_cast<int>(line.at("lines").size());
        } else {
            line["lineNo"] = ++lineNo; // number as in the README: after the repeat expansion
            lines.push_back(std::move(line));
        }
    }
    return lines;
}

// Why a transcript does not apply to a joining client; empty when it does.
std::string SkipReason(const std::vector<json>& lines) {
    static const char* const kOurs[] = { "lobby.info", "lobby.browse", "hello", "ready", "leave", "upload.begin",
                                         "upload.chunk" };
    for (const json& line : lines) {
        if (line.contains("raw") || line.contains("binary")) {
            return "server-side only (raw or binary frame)";
        }
        if (line.value("invalid", false)) {
            return "carries a deliberately invalid message";
        }
        if (line.value("dir", "") == "c2s" && line.contains("msg")) {
            const std::string type = line.at("msg").value("type", "");
            if (std::find(std::begin(kOurs), std::end(kOurs), type) == std::end(kOurs)) {
                return "the client sends " + type + ", which this client never does";
            }
        }
        const std::string dump = line.dump();
        for (const char* other : { "\"$U\"", "\"$UY\"", "\"$BIG\"", "\"$MISSING\"", "\"$Y2\"" }) {
            if (dump.find(other) != std::string::npos) {
                return "uses a file this test plan does not have";
            }
        }
    }
    return {};
}

struct Pending {
    std::string type;
    int seq = -1;
    bool resumes = false;
    bool stream = false;
    json frame;
};

class Player {
  public:
    explicit Player(std::vector<json> lines) : mLines(std::move(lines)) {}

    // Empty on success, else what went wrong.
    std::string Play();
    LobbyPhase Phase() const { return mState.phase; }
    const LobbyState& State() const { return mState; }
    const std::vector<LobbyPhase>& PhasesAfterServerLines() const { return mPhases; }
    const BrowseReply& LastBrowse() const { return mLastBrowse; }
    const std::string& ProbeError() const { return mProbeError; }

  private:
    void Begin(bool preflight, const std::string& storedToken = std::string());
    void Apply(Step step);
    bool PeekResume(size_t from) const;
    std::string Expect(const json& msg, size_t index);
    std::string Where(size_t index, const std::string& what) const;
    std::string Seen() const;

    std::vector<json> mLines;
    LobbyState mState;
    std::vector<Pending> mPending;
    std::vector<LobbyPhase> mPhases;
    std::string mLastToken;
    std::shared_ptr<const HelloData> mPlan = MakePlan();
    bool mHaveSession = false;
    bool mBrowsed = false; // the transcript browsed first: its seq counts the browse requests too
    BrowseReply mLastBrowse;
    std::string mProbeError;
};

void Player::Apply(Step step) {
    mState = std::move(step.state);
    if (!mState.token.empty()) {
        mLastToken = mState.token;
    }
    for (const Effect& e : step.effects) {
        if (e.kind == Effect::Kind::Send) {
            Pending p;
            p.type = e.frame.value("type", "");
            p.seq = e.frame.value("seq", -1);
            p.resumes = e.frame.contains("resume") && !e.frame.at("resume").is_null();
            p.frame = e.frame;
            mPending.push_back(p);
        } else if (e.kind == Effect::Kind::StreamUpload) {
            Pending p;
            p.type = "upload.chunk";
            p.stream = true;
            mPending.push_back(p);
        }
    }
}

// Does the next hello of the transcript resume a member?
bool Player::PeekResume(size_t from) const {
    for (size_t i = from; i < mLines.size(); ++i) {
        if (mLines[i].value("dir", "") == "c2s" && mLines[i].contains("msg") &&
            mLines[i].at("msg").value("type", "") == "hello") {
            const json& resume = mLines[i].at("msg").value("resume", json(nullptr));
            return !resume.is_null();
        }
    }
    return false;
}

std::string Player::Where(size_t index, const std::string& what) const {
    return "line " + std::to_string(mLines[index].value("lineNo", static_cast<int>(index) + 1)) + " (" + what + "): ";
}

// What the session is doing, for a failure message.
std::string Player::Seen() const {
    return std::string(" [phase ") + ToString(mState.phase) + "]";
}

std::string Player::Expect(const json& msg, size_t index) {
    const std::string type = msg.value("type", "");
    const std::string expected = type + (msg.contains("seq") ? " seq " + msg.at("seq").dump() : std::string());
    const std::string where = Where(index, "c2s " + type);
    if (mPending.empty()) {
        return where + "expected frame " + expected + ", the session sent nothing" + Seen();
    }
    const Pending got = mPending.front();
    mPending.erase(mPending.begin());
    const std::string actual = got.type + (got.seq >= 0 ? " seq " + std::to_string(got.seq) : std::string());
    if (got.type != type) {
        return where + "expected frame " + expected + ", the session sent " + actual + Seen();
    }
    // After a browse on the same transcript the server counts the browse request in its seq; the session does not.
    const bool seqCounted = !(mBrowsed && type == "hello");
    if (seqCounted && msg.contains("seq") && got.seq != msg.at("seq").get<int>() && !got.stream) {
        return where + "expected frame " + expected + ", the session sent " + actual + Seen();
    }
    if (type == "hello") {
        const json& resume = msg.value("resume", json(nullptr));
        if (resume.is_null() == got.resumes) {
            return where + "expected hello " + (resume.is_null() ? "without" : "with") + " resume, the session sent hello " +
                   (got.resumes ? "with" : "without") + " resume" + Seen();
        }
        // The lobby reference: { code } or { joinToken }, never both, and the same token the transcript joins by.
        const json lobby = Resolve(msg.at("lobby"));
        const json& sent = got.frame.at("lobby");
        if (lobby.contains("joinToken") ? sent != lobby : (!sent.contains("code") || sent.contains("joinToken"))) {
            return where + "expected hello lobby " + lobby.dump() + ", the session sent " + sent.dump() + Seen();
        }
        if (msg.contains("seat") && got.frame.value("seat", std::string()) != msg.at("seat").get<std::string>()) {
            return where + "expected hello seat " + msg.at("seat").dump() + ", the session sent " +
                   got.frame.value("seat", std::string("none")) + Seen();
        }
    }
    return {};
}

// A new session on the plan; the transcript decides whether lobby.info goes first.
void Player::Begin(bool preflight, const std::string& storedToken) {
    mState = NewSession(mPlan, preflight);
    mState.token = storedToken;
    mHaveSession = true;
    Apply(OnConnected(mState));
}

std::string Player::Play() {
    const auto firstFrame = std::find_if(mLines.begin(), mLines.end(), [](const json& l) {
        return l.value("dir", "") == "c2s" && l.contains("msg");
    });
    const std::string firstType = firstFrame != mLines.end() ? firstFrame->at("msg").value("type", "") : "";
    const bool preflight = firstType == "lobby.info";
    // A transcript that starts with lobby.browse has no session until the reply names a lobby to join by token.
    const bool browseFirst = firstType == "lobby.browse";
    if (firstType == "hello") {
        // A hello that joins by a literal join token, or asks for a seat: the plan says the same.
        const json& msg = firstFrame->at("msg");
        const json lobby = msg.at("lobby");
        const std::string token = lobby.value("joinToken", std::string());
        mPlan = MakePlan(!token.empty() && token[0] != '$' ? token : std::string(), msg.value("seat", std::string()));
    }
    if (!browseFirst) {
        std::string stored;
        if (firstType == "hello") {
            const json& resume = firstFrame->at("msg").value("resume", json(nullptr));
            if (resume.is_string() && resume.get<std::string>()[0] != '$') {
                stored = resume.get<std::string>(); // a token stored by an earlier run (resume-invalid)
            }
        }
        Begin(preflight, stored);
    }

    for (size_t i = 0; i < mLines.size(); ++i) {
        const json& line = mLines[i];
        const std::string dir = line.value("dir", "");
        if (dir == "c2s" && line.at("msg").value("type", "") == "lobby.browse") {
            const json& msg = line.at("msg");
            if (msg != EncodeLobbyBrowse(msg.value("seq", 0))) {
                return Where(i, "c2s lobby.browse") + "differs from EncodeLobbyBrowse: " + EncodeLobbyBrowse(1).dump();
            }
            mBrowsed = true;
        } else if (dir == "s2c" && (!mHaveSession || line.at("msg").value("type", "") == "lobby.browse.reply")) {
            // A probe connection's answer: the session does not see it.
            const ProbeOutcome out = ParseProbeFrame(Resolve(line.at("msg")).dump());
            if (out.kind == ProbeOutcome::Kind::Error) {
                mProbeError = out.error.code;
            } else if (out.kind != ProbeOutcome::Kind::Browse) {
                return Where(i, "s2c") + "is not a browse reply or an error, field " + out.problem;
            } else {
                mLastBrowse = out.browse;
                const auto joinable = std::find_if(out.browse.lobbies.begin(), out.browse.lobbies.end(),
                                                   [](const BrowsedLobby& l) { return l.joinable; });
                if (!mHaveSession && joinable != out.browse.lobbies.end()) {
                    mPlan = MakePlan(joinable->joinToken);
                    Begin(false);
                }
            }
        } else if (dir == "close" && !mHaveSession) {
            continue;
        } else if (dir == "c2s") {
            const json& msg = line.at("msg");
            if (msg.value("type", "") == "leave" && mPending.empty()) {
                Apply(Leave(mState)); // a scripted player action: nothing in the session asks for this frame
            }
            const std::string error = Expect(msg, i);
            if (!error.empty()) {
                return error;
            }
            if (msg.value("type", "") == "upload.chunk") { // the stream effect stands for all the chunk lines
                while (i + 1 < mLines.size() && mLines[i + 1].value("dir", "") == "c2s" &&
                       mLines[i + 1].at("msg").value("type", "") == "upload.chunk") {
                    ++i;
                }
            }
        } else if (dir == "s2c") {
            const ParseOutcome parsed = ParseServerMessage(Resolve(line.at("msg")));
            if (parsed.kind == ParseOutcome::Kind::Invalid) {
                return Where(i, "s2c") + "does not parse, field " + parsed.problem + Seen();
            }
            if (parsed.kind == ParseOutcome::Kind::Message) {
                Apply(Reduce(mState, parsed.message));
            }
            mPhases.push_back(mState.phase);
        } else if (dir == "close") {
            Apply(OnClosed(mState, line.value("code", 0), true));
        } else if (dir == "connect") {
            Step dropped = OnClosed(mState, 1006, true);
            const bool reconnects = std::any_of(dropped.effects.begin(), dropped.effects.end(),
                                                [](const Effect& e) { return e.kind == Effect::Kind::ReconnectIn; });
            if (reconnects) {
                mState = std::move(dropped.state);
            } else { // a new join; a transcript that resumes after a refusal reuses the token it was given
                mState = NewSession(mPlan, false);
                if (PeekResume(i + 1)) {
                    mState.token = mLastToken;
                }
            }
            mPending.clear();
            Apply(OnConnected(mState));
        }
    }
    return {};
}

// What the session must end in, for the transcripts whose end is unambiguous. approval-join and internal-error end
// with the player leaving (Idle); approval-join has been in Started just before (lobby.started). Ready needs every
// own slot `ok`: open-join ends with the slot still `uploading` (ready is sent, the host has not checked it) and
// resume-pending with it `checking`, so both end Pending.
const std::map<std::string, LobbyPhase> kFinalPhase = {
    { "approval-join", LobbyPhase::Idle },        { "open-join", LobbyPhase::Pending },
    { "resume-pending", LobbyPhase::Pending },    { "resume-after-start", LobbyPhase::Started },
    { "start-failure", LobbyPhase::Started },     { "lobby-info", LobbyPhase::Hello },
    { "refused", LobbyPhase::Failed },            { "resume-refused", LobbyPhase::Failed },
    { "resume-invalid", LobbyPhase::Failed },     { "version-mismatch", LobbyPhase::Failed },
    { "lobby-locked", LobbyPhase::Failed },       { "lobby-closed", LobbyPhase::Failed },
    { "lobby-info-unknown-code", LobbyPhase::Failed }, { "lobby-info-rate-limit", LobbyPhase::Failed },
    { "internal-error", LobbyPhase::Idle },
    // Join by token: the same walk as approval-join up to the uploads; a token the server does not know, or a server
    // older than 1.5.0 that knows no joinToken, fails the join.
    { "lobby-browse-join", LobbyPhase::Uploading },    { "lobby-browse-hidden", LobbyPhase::Failed },
    { "join-token-old-server", LobbyPhase::Failed },   { "seat-unavailable", LobbyPhase::Failed },
};

// Phase after each server message of approval-join, up to the first reconnect.
const std::vector<LobbyPhase> kApprovalJoinPhases = {
    LobbyPhase::Hello,     // lobby.info.reply: engine.ap equals ours, hello goes out
    LobbyPhase::Uploading, // welcome: need [world, yaml]
    LobbyPhase::Uploading, // lobby.state: the uploads start
    LobbyPhase::Uploading, // upload.ready: stream the world
    LobbyPhase::Uploading, // upload.done world: begin the yaml
    LobbyPhase::Uploading, // upload.ready
    LobbyPhase::Pending,   // upload.done yaml: nothing left, the host has not approved
    LobbyPhase::Pending,   // admission approved: ready is sent, the slot is still uploading
    LobbyPhase::Pending,   // lobby.state checking
    LobbyPhase::Ready,     // lobby.state ok: every own slot is ok
};

int Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL unit: %s\n", what);
    }
    return ok ? 0 : 1;
}

int UnitChecks() {
    int failures = 0;
    failures += Check(NormalizeLobbyCode("k7qm4xt2") == std::optional<std::string>("K7QM-4XT2"), "code without dash");
    failures += Check(NormalizeLobbyCode(" K7QM-4XT2 ") == std::optional<std::string>("K7QM-4XT2"), "code with spaces");
    failures += Check(NormalizeLobbyCode("K7QM-4XTU") == std::nullopt, "U is not Crockford");
    failures += Check(NormalizeLobbyCode("K7QM4XT") == std::nullopt, "too short");
    failures += Check(ValidateHello(*MakePlan()).empty(), "the sample plan is a valid hello");
    HelloData broken = *MakePlan();
    broken.archipelagoVersion = "0.6";
    failures += Check(!ValidateHello(broken).empty(), "archipelago.version must be X.Y.Z");
    const json hello = EncodeHello(*MakePlan(), "", 7);
    failures += Check(hello.at("resume").is_null() && hello.at("seq") == 7, "hello without a token has resume null");
    failures += Check(ParseServerMessage(std::string("{\"type\":\"from.the.future\"}")).kind == ParseOutcome::Kind::Ignored,
                      "unknown types are ignored");
    failures += Check(ParseServerMessage(std::string("not json")).kind == ParseOutcome::Kind::Invalid, "bad JSON");

    // Join tokens and browsing.
    failures += Check(IsJoinToken(kJoin), "43 URL-safe characters are a join token");
    failures += Check(!IsJoinToken(std::string(42, 'J')) && !IsJoinToken(std::string(42, 'J') + "+") &&
                          !IsJoinToken(std::string(42, 'J') + "="),
                      "a join token is exactly 43 characters of A-Z a-z 0-9 - _");
    const HelloData byToken = *MakePlan(kJoin, "Ghost");
    failures += Check(ValidateHello(byToken).empty(), "a plan that joins by token is a valid hello");
    HelloData both = byToken;
    both.lobbyCode = "K7QM-4XT2";
    failures += Check(!ValidateHello(both).empty(), "a code together with a join token is refused");
    HelloData badToken = byToken;
    badToken.joinToken = "short";
    failures += Check(!ValidateHello(badToken).empty(), "a malformed join token is refused");
    HelloData neither = byToken;
    neither.joinToken.clear();
    failures += Check(!ValidateHello(neither).empty(), "a plan with no code and no token is refused");
    const json tokenHello = EncodeHello(byToken, "", 3);
    failures += Check(tokenHello.at("lobby") == json({ { "joinToken", kJoin } }), "hello names the lobby by joinToken only");
    failures += Check(tokenHello.value("seat", "") == "Ghost", "hello carries the wanted seat");
    failures += Check(!EncodeHello(*MakePlan(), "", 1).contains("seat"), "hello without a wanted seat has no seat");
    failures += Check(EncodeHello(*MakePlan(), "", 1).at("lobby") == json({ { "code", "K7QM-4XT2" } }),
                      "hello names the lobby by code only");
    LobbyRef ref;
    ref.joinToken = kJoin;
    failures += Check(EncodeLobbyInfo(ref, 2).at("lobby") == json({ { "joinToken", kJoin } }),
                      "lobby.info probes a lobby by token");
    failures += Check(EncodeLobbyBrowse(5) ==
                          json({ { "type", "lobby.browse" }, { "seq", 5 },
                                 { "protocol", { { "name", "archipelia-lobby" }, { "versions", json::array({ 1 }) } } } }),
                      "lobby.browse has a type, a seq and the protocol offer");

    // A lobby.browse.reply with a closed lobby and a lobby that holds seats; an info reply with seats and open counts.
    const std::string reply = R"({"type":"lobby.browse.reply","protocol":{"name":"archipelia-lobby","version":1},
      "server":{"name":"Home","version":"1.5.0"},"re":1,"lobbies":[
      {"name":"A","joinToken":")" + kJoin + R"(","engine":{"ap":"0.6.8"},"admission":"open","allowUnlisted":true,
       "joinable":true,"seats":{"total":4,"free":1}},
      {"name":"B","joinToken":")" + std::string(43, 'K') + R"(","engine":{"ap":"0.6.8"},"admission":"host-approval",
       "allowUnlisted":false,"joinable":false,"seats":{"total":2,"free":0}}]})";
    const ProbeOutcome browsed = ParseProbeFrame(reply);
    failures += Check(browsed.kind == ProbeOutcome::Kind::Browse && browsed.browse.lobbies.size() == 2 &&
                          browsed.browse.serverName == "Home" && browsed.browse.lobbies[0].joinable &&
                          !browsed.browse.lobbies[1].joinable && browsed.browse.lobbies[0].seats.free == 1,
                      "a browse reply is read with every lobby");
    const std::string badReply = R"({"type":"lobby.browse.reply","protocol":{"name":"archipelia-lobby","version":1},
      "server":{"name":"Home","version":"1.5.0"},"re":1,"lobbies":[
      {"name":"A","joinToken":"short","engine":{"ap":"0.6.8"},"admission":"open","allowUnlisted":true,
       "joinable":true,"seats":{"total":4,"free":1}}]})";
    const ProbeOutcome invalid = ParseProbeFrame(badReply);
    failures += Check(invalid.kind == ProbeOutcome::Kind::Invalid && invalid.problem == "lobbies.joinToken",
                      "a lobby with a malformed join token makes the reply invalid");
    failures += Check(ParseProbeFrame(R"({"type":"error","code":"bad-message","message":"m","fatal":true,"re":1,"field":"type"})")
                              .error.code == "bad-message",
                      "a probe error is read");
    failures += Check(ParseServerMessage(std::string(R"({"type":"lobby.browse.reply"})")).kind == ParseOutcome::Kind::Ignored,
                      "the session ignores a browse reply");

    // LAN discovery: one server heard from several addresses is listed once, under the best one.
    failures += Check(HostRank("127.0.0.1") == 0 && HostRank("::1") == 0, "loopback ranks lowest");
    failures += Check(HostRank("169.254.10.2") == 1 && HostRank("FE80::1") == 1, "link-local ranks in the middle");
    failures += Check(HostRank("192.168.1.20") == 2 && HostRank("10.0.0.5") == 2, "a LAN address ranks highest");
    failures += Check(BeaconAddress("::1", 38290) == "[::1]:38290" && BeaconAddress("10.0.0.5", 38290) == "10.0.0.5:38290",
                      "an IPv6 beacon host gets brackets");
    return failures;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: lobby_session_test <lobby-protocol fixtures dir>\n");
        return 2;
    }
    int failures = UnitChecks();
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(argv[1])) {
        if (entry.path().extension() == ".jsonl") {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());
    int played = 0;
    int skipped = 0;
    for (const fs::path& file : files) {
        const std::string name = file.stem().string();
        const std::vector<json> lines = LoadLines(file);
        const std::string skip = SkipReason(lines);
        if (!skip.empty()) {
            std::printf("SKIP %s: %s\n", name.c_str(), skip.c_str());
            ++skipped;
            continue;
        }
        Player player(lines);
        std::string error = player.Play();
        const auto expected = kFinalPhase.find(name);
        if (error.empty() && expected != kFinalPhase.end() && player.Phase() != expected->second) {
            error = std::string("ended in ") + ToString(player.Phase()) + ", expected " + ToString(expected->second);
        }
        // Resume edge cases: a token the lobby rejects, a member the host removed and a lobby that ended all end the
        // session with the token dropped and the owner told to delete its saved copy (README, "The member token").
        const std::map<std::string, std::string> kDeadToken = { { "resume-invalid", "resume-invalid" },
                                                                 { "resume-refused", "refused" },
                                                                 { "lobby-closed", "lobby-closed" } };
        const auto dead = kDeadToken.find(name);
        if (error.empty() && dead != kDeadToken.end()) {
            const LobbyState& end = player.State();
            if (!end.failure || end.failure->code != dead->second) {
                error = "the failure should be " + dead->second;
            } else if (!end.token.empty() || !end.forgetToken) {
                error = "the dead token must be dropped (forgetToken)";
            }
        }
        // Browse and join-by-token transcripts: what the browse reply held, and why the failed joins failed.
        const LobbyState& finalState = player.State();
        const BrowseReply& browse = player.LastBrowse();
        if (error.empty() && (name == "lobby-browse" || name == "lobby-browse-join")) {
            if (browse.lobbies.size() != 1 || browse.lobbies[0].name != "Friday seed" ||
                browse.lobbies[0].joinToken != kJoin || browse.lobbies[0].engineAp != "0.6.8" ||
                browse.lobbies[0].admission != "host-approval" || !browse.lobbies[0].joinable ||
                browse.lobbies[0].seats.total != 16 || browse.lobbies[0].seats.free != 16) {
                error = "the browse reply was not read as the fixture states it";
            }
        }
        if (error.empty() && name == "lobby-browse-hidden") {
            if (!browse.lobbies.empty()) {
                error = "after the host hid the lobby the browse must list nothing";
            } else if (!finalState.failure || finalState.failure->code != "lobby-not-found" || finalState.failure->field != "lobby.joinToken") {
                error = "a hidden lobby's join token must fail with lobby-not-found on lobby.joinToken";
            }
        }
        if (error.empty() && name == "join-token-old-server") {
            if (!finalState.failure || finalState.failure->code != "metadata-missing" || finalState.failure->field != "lobby.code") {
                error = "a server without join tokens answers metadata-missing on lobby.code";
            }
        }
        if (error.empty() && name == "lobby-browse-old-server" && player.ProbeError() != "bad-message") {
            error = "a server without lobby.browse answers bad-message";
        }
        if (error.empty() && name == "approval-join") {
            const auto& got = player.PhasesAfterServerLines();
            for (size_t i = 0; i < kApprovalJoinPhases.size() && error.empty(); ++i) {
                if (i >= got.size() || got[i] != kApprovalJoinPhases[i]) {
                    error = "after server message " + std::to_string(i + 1) + " the phase is " +
                            (i < got.size() ? ToString(got[i]) : "missing") + ", expected " +
                            ToString(kApprovalJoinPhases[i]);
                }
            }
        }
        if (error.empty()) {
            std::printf("PASS %s (ends in %s)\n", name.c_str(), ToString(player.Phase()));
        } else {
            std::printf("FAIL %s: %s\n", name.c_str(), error.c_str());
            ++failures;
        }
        ++played;
    }
    std::printf("%d played, %d skipped, %d failed\n", played, skipped, failures);
    return failures == 0 ? 0 : 1;
}
