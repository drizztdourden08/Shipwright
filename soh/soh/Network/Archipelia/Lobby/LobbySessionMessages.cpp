#include "LobbySessionInternal.h"

#include <algorithm>
#include <utility>

// Transitions for the connection and lobby messages. The upload messages are in LobbySessionUploads.cpp.

namespace Archipelia::Lobby::Detail {

namespace {

// The lobby failed to generate or host the multiworld. This is not the end of the session: the host can fix the cause
// and start again (the lobby goes back to locked, then generating), so the failure is only recorded in
// LobbyState::lastFailure, with the server's reason as the text (lobby.failed message), and the session stays in its
// phase, connected, to take a later lobby.started. `stage` is what failed (generate, host), kept in Problem::field.
// `reason` empty = the server gave none (a failed lobby.state or lobby.progress): a plain sentence, which never
// replaces a failure already recorded. The lobby.failed that follows such a state carries the reason and replaces it.
void RecordGenerationFailure(LobbyState& st, const std::string& stage, const std::string& reason) {
    if (reason.empty() && st.lastFailure) {
        return;
    }
    Problem p;
    p.code = "generation-failed";
    p.field = stage;
    p.message = reason.empty() ? std::string("The lobby failed to start the multiworld") +
                                     (stage.empty() ? std::string(".") : " (" + stage + ").")
                               : reason;
    st.lastFailure = std::move(p);
}

} // namespace

void OnInfoReply(Step& s, const InfoReply& m) {
    LobbyState& st = s.state;
    if (st.phase != LobbyPhase::Info) {
        return;
    }
    st.lobbyName = m.lobbyName;
    st.lobbyAp = m.engineAp;
    st.serverPhase = m.phase;
    st.limits = m.limits;
    const HelloData& plan = *st.plan;
    if (m.engineAp != plan.archipelagoVersion) {
        Problem p;
        p.code = "version-mismatch";
        p.lobbyAp = m.engineAp;
        p.field = "archipelago.version";
        p.message = "This lobby runs Archipelago " + m.engineAp + ". " + plan.client.name + " " + plan.client.version +
                    " runs Archipelago " + plan.archipelagoVersion + ". Switch to Archipelago " + m.engineAp +
                    " and join again.";
        Fail(s, std::move(p), false, false);
        return;
    }
    SendHello(s);
}

void OnWelcome(Step& s, const Welcome& m) {
    LobbyState& st = s.state;
    if (st.phase != LobbyPhase::Hello) {
        return;
    }
    st.welcomed = true;
    st.token = m.token;
    st.forgetToken = false;
    st.memberId = m.memberId;
    st.resumed = m.resumed;
    st.admission = m.admission;
    st.trust = m.trust;
    st.serverPhase = m.phase;
    st.lobbyName = m.lobbyName;
    st.lobbyAp = m.engineAp;
    st.limits = m.limits;
    st.attempts = 0;
    st.reconnecting = false;
    st.problem.reset();
    if (m.admission == Admission::Refused || m.admission == Admission::Removed) {
        Problem p;
        p.code = ToString(m.admission);
        p.message = "The host did not accept this player.";
        Fail(s, std::move(p), true, false);
        return;
    }
    QueueUploads(st, m.need); // started by the first lobby.state, as RotP does
    Settle(st);
}

void OnError(Step& s, const ErrorMsg& m) {
    LobbyState& st = s.state;
    if (m.fatal) {
        const bool tokenDead = m.code == "resume-invalid" || m.code == "refused" || m.code == "lobby-closed" ||
                               m.code == "lobby-not-found";
        if (m.code == "refused") {
            st.admission = Admission::Refused;
        }
        Fail(s, ProblemOf(m), tokenDead, false);
        return;
    }
    if (HandleUploadError(s, m)) {
        return;
    }
    if (m.re && st.readySeq != 0 && *m.re == st.readySeq && !st.readyRetried) {
        st.readyRetried = true;
        st.readySeq = Seq(st);
        Emit(s, EncodeReady(true, st.readySeq));
        return;
    }
    st.problem = ProblemOf(m);
}

void OnAdmission(Step& s, const AdmissionMsg& m) {
    LobbyState& st = s.state;
    st.admission = m.state;
    if (m.state == Admission::Refused || m.state == Admission::Removed) {
        Problem p;
        p.code = ToString(m.state);
        p.message = m.reason.empty() ? "The host did not accept this player." : m.reason;
        Fail(s, std::move(p), true, false);
        return;
    }
    MaybeReady(s);
    Settle(st);
}

void OnLobbyState(Step& s, const LobbyStateMsg& m) {
    LobbyState& st = s.state;
    if (!st.welcomed) {
        return;
    }
    st.stateSeen = true;
    st.serverPhase = m.phase;
    st.othersApproved = m.othersApproved;
    st.othersPending = m.othersPending;
    const auto own = std::find_if(m.members.begin(), m.members.end(),
                                  [&](const StateMember& member) { return member.id == st.memberId; });
    if (own != m.members.end()) {
        st.ownReady = own->ready;
        st.admission = own->admission;
        st.slots.clear();
        for (const StateSlot& slot : own->slots) {
            st.slots.push_back({ slot.name, slot.game, slot.status, slot.reason });
        }
        if (own->admission == Admission::Refused || own->admission == Admission::Removed) {
            Problem p;
            p.code = ToString(own->admission);
            p.message = "The host did not accept this player.";
            Fail(s, std::move(p), true, false);
            return;
        }
    }
    if (m.phase == ServerPhase::Closed) {
        Problem p;
        p.code = "lobby-closed";
        p.message = "This lobby has ended.";
        Fail(s, std::move(p), true, false);
        return;
    }
    if (m.phase == ServerPhase::Failed) {
        // The server sends this state just before lobby.failed, which carries the reason and replaces the plain
        // sentence recorded here. After a resume no lobby.failed follows and the sentence stays.
        RecordGenerationFailure(st, std::string(), std::string());
    }
    if (!st.uploadsStarted) {
        StartUploads(s);
    }
    MaybeReady(s);
    Settle(st);
}

void OnProgress(Step& s, const ProgressMsg& m) {
    LobbyState& st = s.state;
    st.serverPhase = m.phase;
    st.progressStep = m.step;
    st.progress = m.fraction;
    st.generationFailure.clear();
    if (m.phase == ServerPhase::Failed) {
        RecordGenerationFailure(st, m.step, std::string());
    } else {
        st.lastFailure.reset(); // the host started again: a new attempt
    }
}

void OnStarted(Step& s, const StartedMsg& m) {
    LobbyState& st = s.state;
    if (!st.active || st.phase == LobbyPhase::Failed) {
        return;
    }
    StartedRoom room;
    room.address = m.address;
    room.localAddress = m.localAddress;
    room.tls = m.tls;
    room.password = m.password;
    room.seed = m.seed;
    room.roomUrl = m.roomUrl;
    room.slotName = st.plan->slots.empty() ? std::string() : st.plan->slots.front().name;
    for (const StartedSlot& slot : m.slots) { // our slot, when the lobby renamed or reordered them
        const bool ours = std::any_of(st.plan->slots.begin(), st.plan->slots.end(),
                                      [&](const SlotEntry& mine) { return mine.name == slot.name; });
        if (ours) {
            room.slotName = slot.name;
            break;
        }
    }
    st.room = std::move(room);
    st.serverPhase = ServerPhase::Hosting;
    st.roomHosting = true;
    st.generationFailure.clear();
    st.lastFailure.reset();
    st.reconnecting = false;
    st.current.reset();
    st.phase = LobbyPhase::Started;
    Order(s, Effect::Kind::RoomReady);
}

void OnLobbyFailed(Step& s, const FailedMsg& m) {
    s.state.serverPhase = ServerPhase::Failed;
    s.state.generationFailure = m.message.empty() ? m.stage : m.message;
    RecordGenerationFailure(s.state, m.stage, s.state.generationFailure);
}

void OnRoomStatus(Step& s, const RoomStatusMsg& m) {
    LobbyState& st = s.state;
    st.roomHosting = m.hosting;
    if (st.room && m.hosting && !m.address.empty() && m.address != st.room->address) {
        st.room->address = m.address;
        st.room->localAddress.clear(); // the old loopback port no longer applies
        Order(s, Effect::Kind::RoomReady);
    }
}

} // namespace Archipelia::Lobby::Detail
