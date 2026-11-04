#include "ErrorTexts.h"

#include <map>

namespace Archipelia {

namespace {

// `what` says what went wrong, `todo` what the player can do. `detail`: the server's own message carries the facts
// (a size, a field, a reason), so it is quoted after `what`.
struct Row {
    const char* what;
    const char* todo;
    bool detail;
};

// Every error code of the lobby-protocol README, then the codes this client makes itself (LobbySession.cpp,
// LobbyClient.cpp).
const std::map<std::string, Row>& LobbyRows() {
    static const std::map<std::string, Row> rows = {
        { "bad-message", { "The lobby could not understand a message from this client.",
                           "Update Ship of Harkinian and try again. If it keeps happening, tell the host.", true } },
        { "protocol-unsupported", { "This lobby speaks a lobby protocol version this client does not.",
                                    "Update Ship of Harkinian, or ask the host to update the server.", false } },
        { "metadata-missing", { "The lobby refused the join details this client sent.",
                                "Check the display name and the slot name on the Lobby page, then join again.", true } },
        { "lobby-not-found", { "This server has no lobby with that code.",
                               "Check the lobby code and the server address with the host.", false } },
        { "lobby-closed", { "This lobby has ended.", "Ask the host for a new lobby code.", false } },
        { "lobby-locked", { "The host has locked this lobby, so nothing can be added or changed.",
                            "Ask the host to unlock it, or wait for the room to start.", false } },
        { "lobby-full", { "This lobby has no free slot left.", "Ask the host to make room, then join again.", false } },
        { "version-mismatch", { "This lobby runs a different Archipelago version than this client.",
                                "Switch to the lobby's version and join again.", true } },
        { "world-version-conflict", { "The version of your apworld does not fit this lobby.",
                                      "Update Ship of Harkinian, or ask the host which version the lobby takes.", true } },
        { "trust-failed", { "The lobby could not verify that your apworld is the signed one.",
                            "Install Ship of Harkinian again from an official release, then join again.", true } },
        { "client-revoked", { "The registry has revoked this version of the client.",
                              "Update Ship of Harkinian to the latest release.", false } },
        { "unlisted-not-allowed", { "This lobby only takes verified (signed) clients.",
                                    "Use an official release, or ask the host to allow unlisted clients.", false } },
        { "refused", { "The host did not accept you, or removed you from the lobby.",
                       "Ask the host if you may join again, then join with the lobby code.", true } },
        { "removed", { "The host removed you from the lobby.",
                       "Ask the host if you may join again, then join with the lobby code.", false } },
        { "resume-invalid", { "The lobby does not know your saved seat any more. The server may have restarted.",
                              "Your saved seat has been cleared.", false } },
        { "resume-replaced", { "Another copy of the client took over your seat.",
                               "Close the other copy, then join again.", false } },
        { "seat-unavailable", { "The seat you asked for is not free.", "Pick another seat, or join without one.", true } },
        { "game-not-allowed", { "This lobby does not take that game.",
                                "Use a slot of a game the lobby lists, or ask the host.", true } },
        { "slot-name-taken", { "Another slot in this lobby already has that name.",
                               "Change your name in the Connect column and join again.", false } },
        { "upload-unexpected", { "The lobby did not expect that file.", "Leave the lobby and join again.", true } },
        { "upload-too-large", { "A file is larger than this lobby accepts.",
                                "Ask the host to raise the limit, or use a smaller file.", true } },
        { "upload-hash-mismatch", { "A file arrived damaged.", "Join again. If it repeats, check your connection.", false } },
        { "yaml-invalid", { "The lobby does not accept your player YAML.",
                            "Fix it in the Archipelago options (the message says what is wrong), then join again.", true } },
        { "world-invalid", { "The lobby does not accept the apworld this client sent.",
                             "Reinstall Ship of Harkinian from an official release and join again.", true } },
        { "consent-refused", { "The host refused to allow your world in this lobby.",
                               "Ask the host, or use an official release of the client.", false } },
        { "rate-limited", { "Too many attempts from this computer.", "Wait before you try again.", false } },
        { "internal", { "The lobby server had an internal problem.", "Tell the host what happened and try again.", true } },
        // Made by this client.
        { "closed-early", { "The lobby closed the connection before the join finished.",
                            "Check the server address and try again.", false } },
        { "connection-failed", { "Could not connect to the lobby server.",
                                 "Check the server address and your network, and that the host is online.", false } },
        { "connection-lost", { "The connection to the lobby was lost and did not come back.",
                               "Press Join lobby to resume your seat once the server is reachable.", false } },
        { "tls-certificate-rejected", { "The server's security certificate is not the one this client trusted before.",
                                        "Only continue if the host changed it. Ask the host to confirm.", true } },
        { "upload-failed", { "An upload to the lobby failed.", "Join again. If it repeats, tell the host.", true } },
        { "bad-frame", { "The lobby sent a message this client could not read.",
                         "Update Ship of Harkinian if the problem stays.", false } },
        { "forbidden", { "The lobby does not allow this client.", "Ask the host what is wrong, then join again.", false } },
        { "browse-unsupported", { "This server is too old to list its lobbies.",
                                  "Switch to Manual and type the lobby code.", false } },
        { "probe-timeout", { "The server did not answer in time.",
                             "Check the server address and that the host is online.", false } },
        { "generation-failed", { "The lobby could not generate or host the multiworld.",
                                 "The host can fix the cause and start again.", true } },
    };
    return rows;
}

struct ApRow {
    const char* what;
    const char* todo;
};

const std::map<std::string, ApRow>& ApRows() {
    static const std::map<std::string, ApRow> rows = {
        { "InvalidSlot", { "The slot name is not part of this room.",
                           "Check the slot name against the room's player list." } },
        { "InvalidGame", { "That slot is not a Ship of Harkinian slot.", "Use the slot name of your Ship of Harkinian player." } },
        { "SlotAlreadyTaken", { "Someone is already connected to that slot.",
                                "Close the other client, or wait a moment and try again." } },
        { "IncompatibleVersion", { "The room does not accept this client's version.",
                                   "Use a Ship of Harkinian build that matches the room's Archipelago version." } },
        { "InvalidPassword", { "The room password is wrong.", "Enter the password the host gave you, or leave it empty." } },
        { "InvalidItemsHandling", { "The room refused how this client handles items.",
                                    "Tell the host: this is a client or server setting mismatch." } },
    };
    return rows;
}

std::string Join(const std::string& what, const std::string& detail, const std::string& todo) {
    std::string out = what;
    if (!detail.empty()) {
        out += " " + detail;
    }
    if (!todo.empty()) {
        out += " " + todo;
    }
    return out;
}

} // namespace

std::string LobbyErrorText(const Lobby::Problem& problem) {
    const auto row = LobbyRows().find(problem.code);
    if (row == LobbyRows().end()) {
        return problem.message.empty() ? problem.code : problem.message; // unknown code: the server's words
    }
    std::string detail;
    if (problem.code == "lobby-not-found" && problem.field == "lobby.joinToken") {
        return "That lobby is gone, or its join token changed. Refresh the list and pick it again, or switch to Manual "
               "and type the lobby code.";
    }
    if (problem.code == "rate-limited") {
        detail = problem.retryAfter > 0 ? "Wait " + std::to_string(problem.retryAfter) + " seconds." : std::string();
        return Join(row->second.what, detail, problem.retryAfter > 0 ? "Then try again." : row->second.todo);
    }
    if (problem.code == "version-mismatch" && !problem.lobbyAp.empty()) {
        detail = "The lobby runs Archipelago " + problem.lobbyAp + ".";
    } else if (row->second.detail && !problem.message.empty()) {
        detail = "(" + problem.message + ")";
        if (!problem.slot.empty()) {
            detail += " Slot: " + problem.slot + ".";
        }
    }
    return Join(row->second.what, detail, row->second.todo);
}

std::string ApRefusalText(const std::string& code) {
    const auto row = ApRows().find(code);
    return row == ApRows().end() ? code : Join(row->second.what, std::string(), row->second.todo);
}

std::string ApRefusalsText(const std::vector<std::string>& codes) {
    std::string text = "The server refused the slot.";
    for (const std::string& code : codes) {
        text += " " + ApRefusalText(code);
    }
    return text;
}

} // namespace Archipelia
