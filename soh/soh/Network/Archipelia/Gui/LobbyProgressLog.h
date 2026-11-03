#pragma once

#ifdef __cplusplus

#include <string>
#include <vector>

#include "soh/Network/Archipelia/Gui/ErrorTexts.h"
#include "soh/Network/Archipelia/Lobby/LobbySession.h"

namespace Archipelia {

enum class LogMark { Ok, Wait, Fail, Note }; // Note: something the player should know, not a step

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
    std::string wait; // what the Pending phase waits for, as last shown
    bool failed = false;
    std::string generation; // the last failed generation shown (LobbyView::lastFailure)

    void Clear() {
        lines.clear();
        tracking = false;
        phase = Lobby::LobbyPhase::Idle;
        finished = -1;
        problem.clear();
        wait.clear();
        failed = false;
        generation.clear();
    }

    // A new line closes the one still waiting.
    void Add(LogMark mark, const std::string& text) {
        if (!lines.empty() && lines.back().mark == LogMark::Wait) {
            lines.back().mark = LogMark::Ok;
        }
        lines.push_back({ mark, text });
    }

    // A note goes above the line still waiting, so that line stays the one the progress updates.
    void AddNote(const std::string& text) {
        const LogLine note{ LogMark::Note, text };
        if (!lines.empty() && lines.back().mark == LogMark::Wait) {
            lines.insert(lines.end() - 1, note);
        } else {
            lines.push_back(note);
        }
    }

    void SetLast(const std::string& text) {
        if (!lines.empty() && lines.back().mark == LogMark::Wait) {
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
            Add(LogMark::Fail, LobbyErrorText(*view.problem));
        }
        if (view.lastFailure && view.lastFailure->message != generation) {
            generation = view.lastFailure->message; // the lobby could not generate: the session stays, the host may retry
            Add(LogMark::Fail, "The lobby could not start the room: " + generation);
        } else if (!view.lastFailure) {
            generation.clear();
        }
        if (view.phase == Lobby::LobbyPhase::Pending && view.phase == phase && PendingText(view) != wait) {
            wait = PendingText(view); // approved, and now the host checks the world or has to allow it
            SetLast(wait);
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
                Done(view.admission == Lobby::Admission::Approved ? "Approved by the host" : "Uploaded the world and the YAML");
                wait = PendingText(view);
                Add(LogMark::Wait, wait);
                break;
            case Lobby::LobbyPhase::Ready:
                Done("Approved by the host, world accepted");
                wait.clear();
                Add(LogMark::Wait, "Ready, waiting for the host to start the room");
                break;
            case Lobby::LobbyPhase::Started:
                Done("Room started" + (view.roomAddress.empty() ? std::string() : " at " + view.roomAddress));
                break;
            case Lobby::LobbyPhase::Failed:
                failed = true;
                Add(LogMark::Fail, view.failure ? LobbyErrorText(*view.failure) : "The join failed.");
                break;
            case Lobby::LobbyPhase::Idle:
                break;
        }
    }

  private:
    // The line of the Pending phase: the approval first, then (once approved) what the host does with the slot.
    static std::string PendingText(const Lobby::LobbyView& view) {
        if (view.admission != Lobby::Admission::Approved) {
            return "Waiting for host approval";
        }
        if (view.slotWait.empty()) {
            return "Approved, waiting for the host to accept the world";
        }
        return std::string("Approved, ") + view.slotWait;
    }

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
