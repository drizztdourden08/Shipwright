#include "ArchipeliaService.h"

#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>

#include "soh/Network/Archipelia/Archipelago/ApClient.h"
#include "soh/Network/Archipelia/Lobby/LobbyMode.h"
#include "soh/Network/Archipelia/Options/ApCVars.h"
#include "soh/Network/Archipelia/Options/OptionsCVars.h"

namespace Archipelia {

namespace {
std::string GetString(const char* cvar, const char* fallback) {
    return CVarGetString(cvar, fallback);
}

void SetString(const char* cvar, const std::string& value) {
    CVarSetString(cvar, value.c_str());
    Ship::Context::GetRawInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
}
} // namespace

ArchipeliaService& ArchipeliaService::GetInstance() {
    static ArchipeliaService instance;
    return instance;
}

Status ArchipeliaService::GetStatus() const {
    if (mMode == ConnectionMode::Lobby) {
        return Lobby::LobbyMode::GetStatus();
    }
    if (mMode != ConnectionMode::Server) {
        return mStatus;
    }
    const ApClient& client = ApClient::GetInstance();
    switch (client.GetState()) {
        case ApState::Connecting:
            return Status::Connecting;
        case ApState::SlotConnected:
        case ApState::Ready:
            return Status::Connected;
        case ApState::Failed:
            return Status::Failed;
        case ApState::Disconnected:
        default:
            // Connect() refused its arguments: nothing was started, but the error tells why
            return client.GetError().empty() ? Status::Disconnected : Status::Failed;
    }
}

ConnectionMode ArchipeliaService::GetMode() const {
    return mMode;
}

void ArchipeliaService::SetMode(ConnectionMode mode) {
    if (mode == mMode) {
        return;
    }
    Disconnect();
    mMode = mode;
}

void ArchipeliaService::Connect() {
    if (mMode == ConnectionMode::Server) {
        ApClient::GetInstance().Connect(GetAddress(), GetSlotName(), GetPassword());
    }
    // Lobby mode needs a lobby code and a YAML, which the menu passes to Lobby::LobbyMode::Start.
}

void ArchipeliaService::Disconnect() {
    if (mMode == ConnectionMode::Server) {
        ApClient::GetInstance().Disconnect();
    } else {
        Lobby::LobbyMode::Leave();
    }
}

std::string ArchipeliaService::GetAddress() const {
    return GetString(CVAR_AP_SERVER_ADDRESS, AP_DEFAULT_SERVER_ADDRESS);
}

void ArchipeliaService::SetAddress(const std::string& address) {
    SetString(CVAR_AP_SERVER_ADDRESS, address);
}

std::string ArchipeliaService::GetSlotName() const {
    return GetString(CVAR_ARCHIPELIA_SLOT_NAME, CVAR_ARCHIPELIA_SLOT_NAME_DEFAULT);
}

void ArchipeliaService::SetSlotName(const std::string& slotName) {
    SetString(CVAR_ARCHIPELIA_SLOT_NAME, slotName);
}

std::string ArchipeliaService::GetPassword() const {
    return GetString(CVAR_AP_PASSWORD, "");
}

void ArchipeliaService::SetPassword(const std::string& password) {
    SetString(CVAR_AP_PASSWORD, password);
}

std::string ArchipeliaService::GetLastError() const {
    return mMode == ConnectionMode::Server ? ApClient::GetInstance().GetError() : Lobby::LobbyMode::LastError();
}

bool ArchipeliaService::IsSnapshotReady() const {
    return mMode == ConnectionMode::Server && ApClient::GetInstance().IsSnapshotReady();
}

} // namespace Archipelia
