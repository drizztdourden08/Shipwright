#include "LobbyMessages.h"

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <utility>

// Client frames and the checks of hello. The server frames are parsed in LobbyParse.cpp.

namespace Archipelia::Lobby {

using json = nlohmann::json;

namespace {

// ---------------------------------------------------------------------------------------------------------------------
// Hello checks (the server's mandatory metadata table)
// ---------------------------------------------------------------------------------------------------------------------

size_t CodePoints(const std::string& s) {
    return static_cast<size_t>(std::count_if(s.begin(), s.end(), [](char c) { return (c & 0xC0) != 0x80; }));
}

bool Printable(const std::string& s, size_t minLen, size_t maxLen) {
    const size_t n = CodePoints(s);
    return n >= minLen && n <= maxLen &&
           std::none_of(s.begin(), s.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7f; });
}

bool IsSha256(const std::string& s) {
    return s.size() == 64 && std::all_of(s.begin(), s.end(), [](char c) {
               return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
           });
}

bool IsClientId(const std::string& s) {
    if (s.size() < 2 || s.size() > 64) {
        return false;
    }
    return std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; }) &&
           s.front() != '-';
}

// X.Y.Z with digits only (Archipelago versions) or, when allowSuffix, SemVer's -pre / +build tail.
bool IsVersion(const std::string& s, bool allowSuffix) {
    size_t i = 0;
    for (int part = 0; part < 3; ++part) {
        const size_t start = i;
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) {
            ++i;
        }
        if (i == start || (part < 2 && (i >= s.size() || s[i] != '.'))) {
            return false;
        }
        if (part < 2) {
            ++i;
        }
    }
    if (i == s.size()) {
        return true;
    }
    return allowSuffix && (s[i] == '-' || s[i] == '+') &&
           std::all_of(s.begin() + static_cast<long>(i) + 1, s.end(), [](char c) {
               return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == '+';
           });
}

bool OneOf(const std::string& s, std::initializer_list<const char*> list) {
    return std::any_of(list.begin(), list.end(), [&](const char* v) { return s == v; });
}

} // namespace

const char* ToString(UploadKind value) {
    return value == UploadKind::World ? "world" : "yaml";
}

std::optional<std::string> NormalizeLobbyCode(const std::string& input) {
    static const std::string kAlphabet = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    std::string upper;
    for (char c : input) {
        if (!std::isspace(static_cast<unsigned char>(c))) {
            upper.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        }
    }
    if (upper.size() == 9 && upper[4] == '-') {
        upper.erase(4, 1);
    }
    if (upper.size() != 8) {
        return std::nullopt;
    }
    for (char& c : upper) {
        c = c == 'I' || c == 'L' ? '1' : (c == 'O' ? '0' : c);
        if (kAlphabet.find(c) == std::string::npos) {
            return std::nullopt;
        }
    }
    return upper.substr(0, 4) + "-" + upper.substr(4);
}

bool IsJoinToken(const std::string& input) {
    return input.size() == 43 && std::all_of(input.begin(), input.end(), [](char c) {
               return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-';
           });
}

std::string ValidateHello(const HelloData& d) {
    if (!d.joinToken.empty()) {
        if (!d.lobbyCode.empty() || !IsJoinToken(d.joinToken)) {
            return "lobby.joinToken: not a join token, or given together with a code";
        }
    } else if (!NormalizeLobbyCode(d.lobbyCode)) {
        return "lobby.code: not a lobby code";
    }
    if (!IsClientId(d.client.id)) {
        return "client.id: not a valid client id";
    }
    if (!Printable(d.client.name, 1, 64)) {
        return "client.name: 1 to 64 printable characters";
    }
    if (!IsVersion(d.client.version, true)) {
        return "client.version: not a SemVer version";
    }
    if (!OneOf(d.client.os, { "windows", "macos", "linux", "android", "web", "other" }) ||
        !OneOf(d.client.arch, { "x64", "arm64", "other" })) {
        return "client.platform: unknown os or arch";
    }
    if (!Printable(d.displayName, 1, 32)) {
        return "player.displayName: 1 to 32 printable characters";
    }
    if (!IsVersion(d.archipelagoVersion, false)) {
        return "archipelago.version: not X.Y.Z";
    }
    if (std::find(d.capabilities.begin(), d.capabilities.end(), "slots.yaml") == d.capabilities.end()) {
        return "capabilities: slots.yaml is required";
    }
    if (d.slots.empty() || d.slots.size() > 8) {
        return "slots: 1 to 8 entries";
    }
    for (const SlotEntry& slot : d.slots) {
        if (!Printable(slot.name, 1, 16) || slot.game.empty() || !IsSha256(slot.yamlSha256) || slot.yamlSize <= 0) {
            return "slots: bad name, game or yaml hash";
        }
    }
    for (const WorldEntry& world : d.worlds) {
        if (world.game.empty() || world.module.empty() || !IsSha256(world.sha256) || world.size <= 0) {
            return "worlds: bad game, module or hash";
        }
    }
    if (static_cast<int64_t>(EncodeHello(d, "", 1).dump().size()) > kPreWelcomeMaxBytes) {
        return "hello: larger than the 65536 bytes the server takes before welcome";
    }
    return {};
}

static json ProtocolOffer() {
    return { { "name", kProtocolName }, { "versions", json::array({ kProtocolVersion }) } };
}

// The protocol's LobbyRef: { code } or { joinToken }, never both.
static json RefJson(const LobbyRef& lobby) {
    return lobby.ByToken() ? json{ { "joinToken", lobby.joinToken } } : json{ { "code", lobby.code } };
}

json EncodeLobbyInfo(const LobbyRef& lobby, int seq) {
    return { { "type", "lobby.info" }, { "seq", seq }, { "protocol", ProtocolOffer() }, { "lobby", RefJson(lobby) } };
}

json EncodeLobbyInfo(const HelloData& data, int seq) {
    return EncodeLobbyInfo(data.Ref(), seq);
}

json EncodeLobbyBrowse(int seq) {
    return { { "type", "lobby.browse" }, { "seq", seq }, { "protocol", ProtocolOffer() } };
}

json EncodeHello(const HelloData& d, const std::string& resumeToken, int seq) {
    json client = { { "id", d.client.id }, { "name", d.client.name }, { "version", d.client.version },
                    { "platform", { { "os", d.client.os }, { "arch", d.client.arch } } } };
    if (!d.client.build.empty()) {
        client["build"] = d.client.build;
    }
    if (!d.client.homepage.empty()) {
        client["homepage"] = d.client.homepage;
    }
    json worlds = json::array();
    for (const WorldEntry& w : d.worlds) {
        json world = { { "game", w.game }, { "module", w.module }, { "worldVersion", w.worldVersion },
                       { "sha256", w.sha256 }, { "size", w.size } };
        if (!w.proofBundle.is_null()) {
            world["proof"] = { { "method", "github-attestation" }, { "bundle", w.proofBundle } };
        }
        worlds.push_back(std::move(world));
    }
    json slots = json::array();
    for (const SlotEntry& s : d.slots) {
        slots.push_back({ { "name", s.name }, { "game", s.game },
                          { "yaml", { { "sha256", s.yamlSha256 }, { "size", s.yamlSize } } } });
    }
    json hello = { { "type", "hello" }, { "seq", seq }, { "protocol", ProtocolOffer() },
                   { "lobby", RefJson(d.Ref()) },
                   { "resume", resumeToken.empty() ? json(nullptr) : json(resumeToken) },
                   { "client", std::move(client) }, { "player", { { "displayName", d.displayName } } },
                   { "archipelago", { { "version", d.archipelagoVersion } } }, { "capabilities", d.capabilities },
                   { "worlds", std::move(worlds) }, { "slots", std::move(slots) } };
    if (!d.seat.empty()) {
        hello["seat"] = d.seat;
    }
    return hello;
}

json EncodeReady(bool ready, int seq) {
    return { { "type", "ready" }, { "seq", seq }, { "ready", ready } };
}

json EncodeLeave() {
    return { { "type", "leave" } };
}

json EncodeUploadBegin(const std::string& sha256, UploadKind kind, int64_t size, int seq) {
    return { { "type", "upload.begin" }, { "seq", seq }, { "sha256", sha256 }, { "kind", ToString(kind) },
             { "size", size } };
}

json EncodeUploadChunk(const std::string& sha256, int64_t offset, const std::string& base64Data) {
    return { { "type", "upload.chunk" }, { "sha256", sha256 }, { "offset", offset }, { "data", base64Data } };
}

} // namespace Archipelia::Lobby
