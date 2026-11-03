#pragma once

// Archipelia: persistent cache of the per-game data packages (location and item names), kept under the app data
// folder instead of apclientpp's default (%LOCALAPPDATA%/Archipelago/Cache). Include apclient.hpp before using the
// returned object, the type is only forward declared here.

#ifdef __cplusplus

#include <filesystem>
#include <memory>

class APDataPackageStore; // apclientpp

namespace Archipelia {

// Files are <dir>/<game>/<checksum>.json, like apclientpp's own store. Failures are logged and never thrown.
std::unique_ptr<APDataPackageStore> MakeApDataPackageStore(const std::filesystem::path& dir);

} // namespace Archipelia

#endif // __cplusplus
