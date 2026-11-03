#pragma once

#ifdef __cplusplus

#include <string>
#include <vector>

#include "soh/Network/Archipelia/Lobby/LobbySession.h"

namespace Archipelia {

enum class LogMark { Ok, Wait, Fail };

struct LogLine {
    LogMark mark;
    std::string text;
};

// Builds the log from what the lobby view shows, one line per step reached. Nothing secret goes in.
struct ProgressLog {
    std::vector<LogLine> lines;
    bool tracking = false;
    Lobby::LobbyPhase phase = Lobby::LobbyPhase::Idle;
    int finished = -1;
    std::string problem;
    bool failed = false;

    void Clear() {
        lines.clear();
        tracking = false;
        phase = Lobby::LobbyPhase::Idle;
        finished = -1;
        problem.clear();
        failed = false;
    }

    // A new line closes the one still waiting.
    void Add(LogMark mark, const std::string& text) {
        if (!lines.empty() && lines.back().mark == LogMark::Wait) {
            lines.back().mark = LogMark::Ok;
        }
        lines.push_back({ mark, text });
    }

    void SetLast(const std::string& text) {
        if (!lines.empty()) {
            lines.back().text = text;
        }
    }

    void Observe(const Lobby::LobbyView& view) {
        if (view.phase == Lobby::LobbyPhase::Idle && !tracking) {
            return;
        }
        tracking = true;
        if (view.phase == Lobby::LobbyPhase::Uploading && view.uploadsFinished != finished) {
            finished = view.uploadsFinished;
            SetLastUploading(view);
        }
        if (view.problem && view.problem->message != problem) {
            problem = view.problem->message;
            Add(LogMark::Fail, "Note: " + problem);
        }
        if (view.phase == phase) {
            return;
        }
        phase = view.phase;
        switch (phase) {
            case Lobby::LobbyPhase::Info:
                Add(LogMark::Wait, "Asking the lobby about itself (lobby.info)");
                break;
            case Lobby::LobbyPhase::Hello:
                if (!view.lobbyAp.empty()) {
                    Add(LogMark::Ok, "lobby.info: joinable, runs Archipelago " + view.lobbyAp);
                }
                Add(LogMark::Wait, "Joining the lobby");
                break;
            case Lobby::LobbyPhase::Uploading:
                Add(LogMark::Ok, view.trust == Lobby::Trust::Verified ? "World verified (signed apworld)"
                                                            : "Joined as an unlisted client (apworld not signed)");
                finished = view.uploadsFinished;
                Add(LogMark::Wait, std::string());
                SetLastUploading(view);
                break;
            case Lobby::LobbyPhase::Pending:
                Done("Uploaded the world and the YAML");
                Add(LogMark::Wait, "Waiting for host approval");
                break;
            case Lobby::LobbyPhase::Ready:
                Done("Approved by the host");
                Add(LogMark::Wait, "Ready, waiting for the host to start the room");
                break;
            case Lobby::LobbyPhase::Started:
                Done("Room started" + (view.roomAddress.empty() ? std::string() : " at " + view.roomAddress));
                break;
            case Lobby::LobbyPhase::Failed:
                failed = true;
                Add(LogMark::Fail, view.failure ? view.failure->message : "The join failed.");
                break;
            case Lobby::LobbyPhase::Idle:
                break;
        }
    }

  private:
    void SetLastUploading(const Lobby::LobbyView& view) {
        if (!lines.empty() && lines.back().mark == LogMark::Wait) {
            SetLast("Uploading the world and the YAML (" + std::to_string(view.uploadsFinished) + "/" +
                    std::to_string(view.uploadsTotal) + ")");
        }
    }

    // Renames the line that was waiting and closes it, or adds a finished line.
    void Done(const std::string& text) {
        if (!lines.empty() && lines.back().mark == LogMark::Wait) {
            lines.back().text = text;
            lines.back().mark = LogMark::Ok;
        } else {
            Add(LogMark::Ok, text);
        }
    }
};

} // namespace Archipelia

#endif // __cplusplus
