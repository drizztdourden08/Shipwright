#pragma once

#ifdef __cplusplus

namespace Archipelia {

enum class ConnectionMode { Lobby, Server };

enum class Status { Disconnected, Connecting, Connected, Failed };

// Facade for the Archipelia integration. Stub for now: holds the selected mode and status, performs no I/O.
class ArchipeliaService {
  public:
    static ArchipeliaService& GetInstance();

    Status GetStatus() const;
    ConnectionMode GetMode() const;
    void SetMode(ConnectionMode mode);

    void Connect();
    void Disconnect();

  private:
    ArchipeliaService() = default;

    Status mStatus = Status::Disconnected;
    ConnectionMode mMode = ConnectionMode::Lobby;
};

} // namespace Archipelia

#endif // __cplusplus
