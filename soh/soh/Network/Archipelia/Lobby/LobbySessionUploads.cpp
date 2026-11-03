#include "LobbySessionInternal.h"

#include <utility>

// Upload bookkeeping and the transitions for slots.ok, upload.ready and upload.done. The world goes first, then the
// YAML: the order is the one of the server's `need` list.

namespace Archipelia::Lobby::Detail {

namespace {

struct Known {
    UploadKind kind;
    int64_t size;
};

std::optional<Known> FindKnown(const HelloData& plan, const std::string& sha256) {
    for (const WorldEntry& world : plan.worlds) {
        if (world.sha256 == sha256) {
            return Known{ UploadKind::World, world.size };
        }
    }
    for (const SlotEntry& slot : plan.slots) {
        if (slot.yamlSha256 == sha256) {
            return Known{ UploadKind::Yaml, slot.yamlSize };
        }
    }
    return std::nullopt;
}

} // namespace

// A client uploads exactly the hashes of the last `need`, in that order. A hash we never declared is skipped.
void QueueUploads(LobbyState& st, const std::vector<std::string>& need) {
    st.queue.clear();
    for (const std::string& sha : need) {
        if (FindKnown(*st.plan, sha)) {
            st.queue.push_back(sha);
        }
    }
    st.current.reset();
    st.uploadsTotal = static_cast<int>(st.queue.size());
    st.uploadsFinished = 0;
    st.uploadsStarted = false;
    st.uploadsDone = st.queue.empty();
}

namespace {

void BeginUpload(Step& s, UploadCursor cursor) {
    LobbyState& st = s.state;
    cursor.seq = Seq(st);
    Emit(s, EncodeUploadBegin(cursor.sha256, cursor.kind, cursor.size, cursor.seq));
    st.current = std::move(cursor);
}

void NextUpload(Step& s) {
    LobbyState& st = s.state;
    st.current.reset();
    if (st.queue.empty()) {
        st.uploadsDone = true;
        MaybeReady(s);
        return;
    }
    const std::string sha = st.queue.front();
    st.queue.erase(st.queue.begin());
    const std::optional<Known> known = FindKnown(*st.plan, sha);
    if (!known) { // QueueUploads keeps only known hashes, so this is only a guard
        NextUpload(s);
        return;
    }
    UploadCursor cursor;
    cursor.sha256 = sha;
    cursor.kind = known->kind;
    cursor.size = known->size;
    BeginUpload(s, std::move(cursor));
}

} // namespace

void StartUploads(Step& s) {
    s.state.uploadsStarted = true;
    NextUpload(s);
}

bool HandleUploadError(Step& s, const ErrorMsg& m) {
    LobbyState& st = s.state;
    const bool mine = st.current && ((m.re && *m.re == st.current->seq) || m.code == "upload-hash-mismatch");
    if (!mine) {
        return false;
    }
    if (m.code == "upload-hash-mismatch" && st.current->attempt < kUploadRetries) {
        UploadCursor again = *st.current;
        again.attempt += 1;
        BeginUpload(s, std::move(again));
        return true;
    }
    Fail(s, ProblemOf(m), true, true);
    return true;
}

void OnSlotsOk(Step& s, const SlotsOkMsg& m) {
    LobbyState& st = s.state;
    QueueUploads(st, m.need);
    StartUploads(s);
    Settle(st);
}

void OnUploadReady(Step& s, const UploadReadyMsg& m) {
    LobbyState& st = s.state;
    if (!st.current || st.current->sha256 != m.sha256) {
        return;
    }
    if (m.offset < 0 || m.offset > st.current->size) {
        Problem p;
        p.code = "upload-failed";
        p.message = "The server asked to resume the upload from a bad offset.";
        Fail(s, std::move(p), true, true);
        return;
    }
    Effect e;
    e.kind = Effect::Kind::StreamUpload;
    e.sha256 = m.sha256;
    e.offset = m.offset;
    s.effects.push_back(std::move(e));
}

void OnUploadDone(Step& s, const UploadDoneMsg& m) {
    LobbyState& st = s.state;
    if (!st.current || st.current->sha256 != m.sha256) {
        return;
    }
    if (!m.ok) {
        Problem p;
        p.code = "upload-failed";
        p.message = "The server could not store the file.";
        Fail(s, std::move(p), true, true);
        return;
    }
    st.uploadsFinished += 1;
    NextUpload(s);
    Settle(st);
}

} // namespace Archipelia::Lobby::Detail
