#include "ArchipeliaService.h"

namespace Archipelia {

ArchipeliaService& ArchipeliaService::GetInstance() {
    static ArchipeliaService instance;
    return instance;
}

Status ArchipeliaService::GetStatus() const {
    return mStatus;
}

ConnectionMode ArchipeliaService::GetMode() const {
    return mMode;
}

void ArchipeliaService::SetMode(ConnectionMode mode) {
    mMode = mode;
}

void ArchipeliaService::Connect() {
    // Intentionally a no-op: networking is not implemented yet.
}

void ArchipeliaService::Disconnect() {
    // Intentionally a no-op: networking is not implemented yet.
}

} // namespace Archipelia
