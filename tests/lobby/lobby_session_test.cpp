// Feeds the fixtures of the lobby-protocol package (fixtures/*.jsonl) through LobbySession and checks, for each
// scenario that applies to a joining client, that
//   - every frame the fixture expects from the client (c2s) is the next frame the session asks to send (type, seq,
//     and for hello whether it resumes), with upload.chunk lines matched by the StreamUpload effect, and
//   - the phase after the whole transcript, and for approval-join after each server message, is the expected one.
// Only LobbyMessages, LobbyParse and the LobbySession files are linked: no OpenSSL, no websocketpp, no game code.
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

#include "soh/Network/Archipelia/Lobby/LobbySession.h"

using json = nlohmann::json;
using namespace Archipelia::Lobby;
namespace fs = std::filesystem;

namespace {

const std::string kW(64, 'a');
const std::string kY(64, 'b');
const std::string kToken(43, 'T');

std::shared_ptr<const HelloData> MakePlan() {
    auto plan = std::make_shared<HelloData>();
    plan->lobbyCode = "K7QM-4XT2";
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
            { "$W", kW },           { "$Y", kY },        { "$member", "m_2" }, { "$token", kToken },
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
    std::ifstream file(path);
    std::string text;
    while (std::getline(file, text)) {
        if (text.empty()) {
            continue;
        }
        const json line = json::parse(text);
        if (line.value("dir", "") == "repeat") {
            for (int i = 0; i < line.value("times", 1); ++i) {
                for (const json& inner : line.at("lines")) {
                    lines.push_back(inner);
                }
            }
        } else {
            lines.push_back(line);
        }
    }
    return lines;
}

// Why a transcript does not apply to a joining client; empty when it does.
std::string SkipReason(const std::vector<json>& lines) {
    static const char* const kOurs[] = { "lobby.info", "hello", "ready", "leave", "upload.begin", "upload.chunk" };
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
};

class Player {
  public:
    explicit Player(std::vector<json> lines) : mLines(std::move(lines)) {}

    // Empty on success, else what went wrong.
    std::string Play();
    LobbyPhase Phase() const { return mState.phase; }
    const std::vector<LobbyPhase>& PhasesAfterServerLines() const { return mPhases; }

  private:
    void Apply(Step step);
    bool PeekResume(size_t from) const;
    std::string Expect(const json& msg, size_t index);

    std::vector<json> mLines;
    LobbyState mState;
    std::vector<Pending> mPending;
    std::vector<LobbyPhase> mPhases;
    std::string mLastToken;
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

std::string Player::Expect(const json& msg, size_t index) {
    const std::string type = msg.value("type", "");
    const std::string where = "line " + std::to_string(index + 1) + " (c2s " + type + "): ";
    if (mPending.empty()) {
        return where + "the session sent nothing";
    }
    const Pending got = mPending.front();
    mPending.erase(mPending.begin());
    if (got.type != type) {
        return where + "the session sent " + got.type;
    }
    if (msg.contains("seq") && got.seq != msg.at("seq").get<int>() && !got.stream) {
        return where + "seq " + std::to_string(got.seq) + " instead of " + std::to_string(msg.at("seq").get<int>());
    }
    if (type == "hello") {
        const json& resume = msg.value("resume", json(nullptr));
        if (resume.is_null() == got.resumes) {
            return where + (got.resumes ? "resumes, the fixture does not" : "does not resume, the fixture does");
        }
    }
    return {};
}

std::string Player::Play() {
    const auto firstFrame = std::find_if(mLines.begin(), mLines.end(), [](const json& l) {
        return l.value("dir", "") == "c2s" && l.contains("msg");
    });
    const bool preflight = firstFrame != mLines.end() && firstFrame->at("msg").value("type", "") == "lobby.info";
    mState = NewSession(MakePlan(), preflight);
    if (firstFrame != mLines.end() && firstFrame->at("msg").value("type", "") == "hello") {
        const json& resume = firstFrame->at("msg").value("resume", json(nullptr));
        if (resume.is_string() && resume.get<std::string>()[0] != '$') {
            mState.token = resume.get<std::string>(); // a token stored by an earlier run (resume-invalid)
        }
    }
    Apply(OnConnected(mState));

    for (size_t i = 0; i < mLines.size(); ++i) {
        const json& line = mLines[i];
        const std::string dir = line.value("dir", "");
        if (dir == "c2s") {
            const json& msg = line.at("msg");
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
                return "line " + std::to_string(i + 1) + " (s2c): does not parse, field " + parsed.problem;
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
                mState = NewSession(MakePlan(), false);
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

// What the session must end in, for the transcripts whose end is unambiguous.
const std::map<std::string, LobbyPhase> kFinalPhase = {
    { "approval-join", LobbyPhase::Ready },       { "open-join", LobbyPhase::Ready },
    { "resume-pending", LobbyPhase::Ready },      { "resume-after-start", LobbyPhase::Started },
    { "start-failure", LobbyPhase::Started },     { "lobby-info", LobbyPhase::Hello },
    { "refused", LobbyPhase::Failed },            { "resume-refused", LobbyPhase::Failed },
    { "resume-invalid", LobbyPhase::Failed },     { "version-mismatch", LobbyPhase::Failed },
    { "lobby-locked", LobbyPhase::Failed },       { "lobby-closed", LobbyPhase::Failed },
    { "lobby-info-unknown-code", LobbyPhase::Failed },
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
    LobbyPhase::Ready,     // admission approved: ready is sent
    LobbyPhase::Ready,     // lobby.state checking
    LobbyPhase::Ready,     // lobby.state ok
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
