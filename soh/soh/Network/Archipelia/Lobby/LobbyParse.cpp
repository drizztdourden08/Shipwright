#include "LobbyMessages.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

// Server frames: text -> typed message. The client frames and the hello checks are in LobbyMessages.cpp.

namespace Archipelia::Lobby {

using json = nlohmann::json;

namespace {

// ---------------------------------------------------------------------------------------------------------------------
// Reading helpers: every one throws BadField(path) so ParseServerMessage can say which field is wrong.
// ---------------------------------------------------------------------------------------------------------------------

struct BadField : std::runtime_error {
    using std::runtime_error::runtime_error;
};

std::string Join(const std::string& where, const char* key) {
    return where.empty() ? std::string(key) : where + "." + key;
}

const json& Req(const json& o, const char* key, const std::string& where) {
    if (!o.is_object() || !o.contains(key)) {
        throw BadField(Join(where, key));
    }
    return o.at(key);
}

std::string Str(const json& o, const char* key, const std::string& where) {
    const json& v = Req(o, key, where);
    if (!v.is_string()) {
        throw BadField(Join(where, key));
    }
    return v.get<std::string>();
}

int64_t Int(const json& o, const char* key, const std::string& where) {
    const json& v = Req(o, key, where);
    if (!v.is_number_integer()) {
        throw BadField(Join(where, key));
    }
    return v.get<int64_t>();
}

bool Bool(const json& o, const char* key, const std::string& where) {
    const json& v = Req(o, key, where);
    if (!v.is_boolean()) {
        throw BadField(Join(where, key));
    }
    return v.get<bool>();
}

std::string OptStr(const json& o, const char* key) {
    return o.is_object() && o.contains(key) && o.at(key).is_string() ? o.at(key).get<std::string>() : std::string();
}

std::vector<std::string> StrList(const json& o, const char* key, const std::string& where) {
    const json& v = Req(o, key, where);
    if (!v.is_array()) {
        throw BadField(Join(where, key));
    }
    std::vector<std::string> out;
    for (const json& item : v) {
        if (!item.is_string()) {
            throw BadField(Join(where, key));
        }
        out.push_back(item.get<std::string>());
    }
    return out;
}

template <typename E, size_t N> E EnumOf(const std::string& text, const std::pair<const char*, E> (&table)[N],
                                         const std::string& path) {
    for (const auto& [name, value] : table) {
        if (text == name) {
            return value;
        }
    }
    throw BadField(path);
}

const std::pair<const char*, ServerPhase> kPhases[] = {
    { "open", ServerPhase::Open },       { "locked", ServerPhase::Locked },   { "generating", ServerPhase::Generating },
    { "hosting", ServerPhase::Hosting }, { "closed", ServerPhase::Closed },   { "failed", ServerPhase::Failed },
};
const std::pair<const char*, Admission> kAdmissions[] = {
    { "pending", Admission::Pending }, { "approved", Admission::Approved },
    { "refused", Admission::Refused }, { "removed", Admission::Removed },
};
const std::pair<const char*, Trust> kTrusts[] = { { "verified", Trust::Verified }, { "unlisted", Trust::Unlisted } };
const std::pair<const char*, SlotStatus> kSlotStates[] = {
    { "uploading", SlotStatus::Uploading }, { "checking", SlotStatus::Checking },
    { "waiting-consent", SlotStatus::WaitingConsent }, { "ok", SlotStatus::Ok }, { "refused", SlotStatus::Refused },
};
const std::pair<const char*, RoomTls> kTlsModes[] = {
    { "yes", RoomTls::Yes }, { "no", RoomTls::No }, { "auto", RoomTls::Auto },
};

ServerPhase PhaseField(const json& o, const char* key, const std::string& where) {
    return EnumOf(Str(o, key, where), kPhases, Join(where, key));
}

Limits ReadLimits(const json& o) {
    const json& l = Req(o, "limits", "");
    Limits out;
    out.maxMessageBytes = Int(l, "maxMessageBytes", "limits");
    out.chunkBytes = Int(l, "chunkBytes", "limits");
    out.maxWorldBytes = Int(l, "maxWorldBytes", "limits");
    out.maxYamlBytes = Int(l, "maxYamlBytes", "limits");
    out.maxMemberBytes = Int(l, "maxMemberBytes", "limits");
    if (out.chunkBytes <= 0 || out.maxMessageBytes <= 0) {
        throw BadField("limits");
    }
    return out;
}

// ---------------------------------------------------------------------------------------------------------------------
// One reader per server message type
// ---------------------------------------------------------------------------------------------------------------------

OpenSeats ReadOpenSeats(const json& o, const std::string& where) {
    return OpenSeats{ static_cast<int>(Int(o, "total", where)), static_cast<int>(Int(o, "free", where)) };
}

InfoReply ReadInfoReply(const json& j) {
    const json& lobby = Req(j, "lobby", "");
    InfoReply m;
    m.lobbyName = Str(lobby, "name", "lobby");
    m.engineAp = Str(Req(lobby, "engine", "lobby"), "ap", "lobby.engine");
    m.phase = PhaseField(lobby, "phase", "lobby");
    m.joinable = Bool(lobby, "joinable", "lobby");
    m.admission = Str(lobby, "admission", "lobby");
    m.allowUnlisted = Bool(lobby, "allowUnlisted", "lobby");
    if (lobby.contains("seats") && lobby.at("seats").is_array()) {
        for (const json& seat : lobby.at("seats")) {
            m.seats.push_back({ Str(seat, "name", "lobby.seats"), Bool(seat, "free", "lobby.seats") });
        }
    }
    if (lobby.contains("open") && lobby.at("open").is_object()) {
        m.open = ReadOpenSeats(lobby.at("open"), "lobby.open");
    }
    m.limits = ReadLimits(j);
    return m;
}

Welcome ReadWelcome(const json& j) {
    const json& lobby = Req(j, "lobby", "");
    const json& member = Req(j, "member", "");
    Welcome m;
    m.lobbyId = Str(lobby, "id", "lobby");
    m.lobbyName = Str(lobby, "name", "lobby");
    m.engineAp = Str(Req(lobby, "engine", "lobby"), "ap", "lobby.engine");
    m.phase = PhaseField(lobby, "phase", "lobby");
    m.memberId = Str(member, "id", "member");
    m.token = Str(member, "token", "member");
    m.admission = EnumOf(Str(member, "admission", "member"), kAdmissions, "member.admission");
    m.trust = EnumOf(Str(member, "trust", "member"), kTrusts, "member.trust");
    m.resumed = member.contains("resumed") && member.at("resumed") == true;
    m.need = StrList(j, "need", "");
    m.limits = ReadLimits(j);
    return m;
}

ErrorMsg ReadError(const json& j) {
    ErrorMsg m;
    m.code = Str(j, "code", "");
    m.message = Str(j, "message", "");
    m.fatal = Bool(j, "fatal", "");
    if (j.contains("re") && j.at("re").is_number_integer()) {
        m.re = j.at("re").get<int>();
    }
    m.field = OptStr(j, "field");
    m.slot = OptStr(j, "slot");
    m.lobbyAp = OptStr(j, "lobbyAp");
    if (j.contains("retryAfter") && j.at("retryAfter").is_number()) {
        m.retryAfter = static_cast<int>(j.at("retryAfter").get<double>());
    }
    return m;
}

AdmissionMsg ReadAdmission(const json& j) {
    AdmissionMsg m;
    m.state = EnumOf(Str(j, "state", ""), kAdmissions, "state");
    m.reason = OptStr(j, "reason");
    return m;
}

LobbyStateMsg ReadLobbyState(const json& j) {
    LobbyStateMsg m;
    m.rev = Int(j, "rev", "");
    m.phase = PhaseField(j, "phase", "");
    for (const json& member : Req(j, "members", "")) {
        StateMember out;
        out.id = Str(member, "id", "members");
        const std::string admission = OptStr(member, "admission");
        out.admission = admission.empty() ? Admission::Pending : EnumOf(admission, kAdmissions, "members.admission");
        out.ready = member.contains("ready") && member.at("ready") == true;
        if (member.contains("slots") && member.at("slots").is_array()) {
            for (const json& slot : member.at("slots")) {
                StateSlot s;
                s.name = Str(slot, "name", "members.slots");
                s.game = OptStr(slot, "game");
                const std::string state = OptStr(slot, "state");
                s.status = state.empty() ? SlotStatus::Uploading : EnumOf(state, kSlotStates, "members.slots.state");
                s.reason = OptStr(slot, "reason");
                out.slots.push_back(std::move(s));
            }
        }
        m.members.push_back(std::move(out));
    }
    if (j.contains("others") && j.at("others").is_object()) {
        const json& others = j.at("others");
        m.othersApproved = static_cast<int>(Int(others, "approved", "others"));
        m.othersPending = static_cast<int>(Int(others, "pending", "others"));
    }
    return m;
}

ProgressMsg ReadProgress(const json& j) {
    ProgressMsg m;
    m.phase = PhaseField(j, "phase", "");
    m.step = Str(j, "step", "");
    const json& fraction = Req(j, "fraction", "");
    if (!fraction.is_number()) {
        throw BadField("fraction");
    }
    m.fraction = std::clamp(fraction.get<double>(), 0.0, 1.0);
    return m;
}

StartedMsg ReadStarted(const json& j) {
    const json& room = Req(j, "room", "");
    StartedMsg m;
    m.seed = Str(j, "seed", "");
    m.engineAp = Str(Req(j, "engine", ""), "ap", "engine");
    m.address = Str(room, "address", "room");
    m.host = Str(room, "host", "room");
    m.port = static_cast<int>(Int(room, "port", "room"));
    m.tls = EnumOf(Str(room, "tls", "room"), kTlsModes, "room.tls");
    m.password = OptStr(room, "password");
    m.localAddress = OptStr(room, "localAddress");
    m.roomUrl = OptStr(room, "roomUrl");
    for (const json& slot : Req(j, "slots", "")) {
        StartedSlot s;
        s.name = Str(slot, "name", "slots");
        s.game = OptStr(slot, "game");
        s.team = slot.contains("team") && slot.at("team").is_number_integer() ? slot.at("team").get<int>() : 0;
        m.slots.push_back(std::move(s));
    }
    return m;
}

RoomStatusMsg ReadRoomStatus(const json& j) {
    const std::string state = Str(j, "state", "");
    if (state != "hosting" && state != "stopped") {
        throw BadField("state");
    }
    return RoomStatusMsg{ state == "hosting", OptStr(j, "address") };
}

BrowseReply ReadBrowseReply(const json& j) {
    const json& server = Req(j, "server", "");
    BrowseReply m;
    m.serverName = Str(server, "name", "server");
    m.serverVersion = Str(server, "version", "server");
    const json& lobbies = Req(j, "lobbies", "");
    if (!lobbies.is_array()) {
        throw BadField("lobbies");
    }
    for (const json& item : lobbies) {
        BrowsedLobby lobby;
        lobby.name = Str(item, "name", "lobbies");
        lobby.joinToken = Str(item, "joinToken", "lobbies");
        if (!IsJoinToken(lobby.joinToken)) {
            throw BadField("lobbies.joinToken");
        }
        lobby.engineAp = Str(Req(item, "engine", "lobbies"), "ap", "lobbies.engine");
        lobby.admission = Str(item, "admission", "lobbies");
        lobby.allowUnlisted = Bool(item, "allowUnlisted", "lobbies");
        lobby.joinable = Bool(item, "joinable", "lobbies");
        lobby.seats = ReadOpenSeats(Req(item, "seats", "lobbies"), "lobbies.seats");
        m.lobbies.push_back(std::move(lobby));
    }
    return m;
}

ParseOutcome Parse(const json& frame) {
    ParseOutcome out;
    if (!frame.is_object() || !frame.contains("type") || !frame.at("type").is_string()) {
        out.kind = ParseOutcome::Kind::Invalid;
        out.problem = "type";
        return out;
    }
    const std::string type = frame.at("type").get<std::string>();
    try {
        out.kind = ParseOutcome::Kind::Message;
        if (type == "lobby.info.reply") {
            out.message = ReadInfoReply(frame);
        } else if (type == "welcome") {
            out.message = ReadWelcome(frame);
        } else if (type == "error") {
            out.message = ReadError(frame);
        } else if (type == "admission") {
            out.message = ReadAdmission(frame);
        } else if (type == "lobby.state") {
            out.message = ReadLobbyState(frame);
        } else if (type == "lobby.progress") {
            out.message = ReadProgress(frame);
        } else if (type == "lobby.started") {
            out.message = ReadStarted(frame);
        } else if (type == "lobby.failed") {
            out.message = FailedMsg{ Str(frame, "stage", ""), Str(frame, "message", "") };
        } else if (type == "room.status") {
            out.message = ReadRoomStatus(frame);
        } else if (type == "slots.ok") {
            out.message = SlotsOkMsg{ StrList(frame, "need", "") };
        } else if (type == "upload.ready") {
            out.message = UploadReadyMsg{ Str(frame, "sha256", ""), Int(frame, "offset", "") };
        } else if (type == "upload.done") {
            out.message = UploadDoneMsg{ Str(frame, "sha256", ""), Bool(frame, "ok", "") };
        } else {
            out.kind = ParseOutcome::Kind::Ignored; // unknown type, lobby.browse.reply, file.chunk, file.done
        }
    } catch (const BadField& e) {
        out.kind = ParseOutcome::Kind::Invalid;
        out.problem = e.what();
    }
    return out;
}

} // namespace

const char* ToString(ServerPhase value) {
    for (const auto& [name, phase] : kPhases) {
        if (phase == value) {
            return name;
        }
    }
    return "open";
}

const char* ToString(Admission value) {
    for (const auto& [name, admission] : kAdmissions) {
        if (admission == value) {
            return name;
        }
    }
    return "pending";
}

ParseOutcome ParseServerMessage(const json& frame) {
    return Parse(frame);
}

ProbeOutcome ParseProbeFrame(const std::string& text) {
    ProbeOutcome out;
    const json frame = json::parse(text, nullptr, false);
    if (frame.is_discarded() || !frame.is_object() || !frame.contains("type") || !frame.at("type").is_string()) {
        out.kind = ProbeOutcome::Kind::Invalid;
        out.problem = "frame";
        return out;
    }
    const std::string type = frame.at("type").get<std::string>();
    try {
        if (type == "lobby.browse.reply") {
            out.browse = ReadBrowseReply(frame);
            out.kind = ProbeOutcome::Kind::Browse;
        } else if (type == "lobby.info.reply") {
            out.info = ReadInfoReply(frame);
            out.kind = ProbeOutcome::Kind::Info;
        } else if (type == "error") {
            out.error = ReadError(frame);
            out.kind = ProbeOutcome::Kind::Error;
        }
    } catch (const BadField& e) {
        out.kind = ProbeOutcome::Kind::Invalid;
        out.problem = e.what();
    }
    return out;
}

ParseOutcome ParseServerMessage(const std::string& text) {
    json frame = json::parse(text, nullptr, false);
    if (frame.is_discarded() || !frame.is_object()) {
        ParseOutcome out;
        out.kind = ParseOutcome::Kind::Invalid;
        out.problem = "frame";
        return out;
    }
    return Parse(frame);
}

} // namespace Archipelia::Lobby
