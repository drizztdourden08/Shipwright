#include "LobbySeat.h"

#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>
#include <ship/window/gui/Gui.h>

#include "LobbyCVars.h"

namespace Archipelia::Lobby::Seat {

namespace {

std::string sSavedToken; // what the CVars hold now, to write only on a change
std::string sSavedMemberId;

std::string CVarText(const char* name) {
    const char* value = CVarGetString(name, "");
    return value == nullptr ? std::string() : std::string(value);
}

void RequestCVarSave() {
    Ship::Context::GetRawInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
}

SavedSeat Load() {
    return { CVarText(CVAR_LOBBY_TOKEN), CVarText(CVAR_LOBBY_MEMBER_ID), CVarText(CVAR_LOBBY_SEAT_ADDRESS),
             CVarText(CVAR_LOBBY_SEAT_CODE) };
}

} // namespace

SavedSeat Matching(const std::string& address, const std::string& normalizedCode) {
    SavedSeat seat = Load();
    if (seat.token.empty() || seat.address != address || seat.code != normalizedCode) {
        return SavedSeat();
    }
    return seat;
}

void Remember(const std::string& token, const std::string& memberId) {
    sSavedToken = token;
    sSavedMemberId = memberId;
}

void Save(const std::string& token, const std::string& memberId, const std::string& address,
          const std::string& normalizedCode) {
    if (token == sSavedToken && memberId == sSavedMemberId) {
        return;
    }
    CVarSetString(CVAR_LOBBY_TOKEN, token.c_str());
    CVarSetString(CVAR_LOBBY_MEMBER_ID, memberId.c_str());
    CVarSetString(CVAR_LOBBY_SEAT_ADDRESS, address.c_str());
    CVarSetString(CVAR_LOBBY_SEAT_CODE, normalizedCode.c_str());
    RequestCVarSave();
    Remember(token, memberId);
}

void Forget() {
    if (!Load().token.empty() || !sSavedToken.empty()) {
        CVarClear(CVAR_LOBBY_TOKEN);
        CVarClear(CVAR_LOBBY_MEMBER_ID);
        CVarClear(CVAR_LOBBY_SEAT_ADDRESS);
        CVarClear(CVAR_LOBBY_SEAT_CODE);
        RequestCVarSave();
    }
    Remember(std::string(), std::string());
}

} // namespace Archipelia::Lobby::Seat
