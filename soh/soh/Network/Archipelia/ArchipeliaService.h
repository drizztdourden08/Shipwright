#pragma once

#ifdef __cplusplus

#include <string>

namespace Archipelia {

enum class ConnectionMode { Lobby, Server };

enum class Status { Disconnected, Connecting, Connected, Failed };

// Facade for the Archipelia integration. In Server mode it delegates to Archipelago/ApClient (plain Archipelago room);
// Lobby mode is not implemented yet and stays Disconnected. The connection fields live in CVars (Options/ApCVars.h),
// so the menu widgets and this class always agree.
class ArchipeliaService {
  public:
    static ArchipeliaService& GetInstance();

    Status GetStatus() const;
    ConnectionMode GetMode() const;
    void SetMode(ConnectionMode mode);

    void Connect();
    void Disconnect();

    // Server mode connection fields. Setters persist the CVar.
    std::string GetAddress() const;
    void SetAddress(const std::string& address);
    std::string GetSlotName() const;
    void SetSlotName(const std::string& slotName);
    std::string GetPassword() const;
    void SetPassword(const std::string& password);

    // Why the last connection attempt failed, empty otherwise.
    std::string GetLastError() const;
    // True once the room data (slot data, scouts, groups, hints) is complete and a seed can be built.
    bool IsSnapshotReady() const;

  private:
    ArchipeliaService() = default;

    Status mStatus = Status::Disconnected;
    ConnectionMode mMode = ConnectionMode::Lobby;
};

} // namespace Archipelia

#endif // __cplusplus
