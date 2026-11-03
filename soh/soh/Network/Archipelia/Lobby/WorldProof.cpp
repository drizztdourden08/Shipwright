#include "WorldProof.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

#include <zlib.h>

namespace Archipelia::Lobby {

namespace {

namespace fs = std::filesystem;

constexpr size_t kMaxManifestBytes = 1 << 20;
constexpr uint32_t kEndSignature = 0x06054b50;
constexpr uint32_t kCentralSignature = 0x02014b50;
constexpr uint32_t kLocalSignature = 0x04034b50;

uint32_t Le(const std::string& z, size_t at, size_t bytes) {
    if (at + bytes > z.size()) {
        throw std::runtime_error("The apworld is not a valid zip file.");
    }
    uint32_t value = 0;
    for (size_t i = 0; i < bytes; ++i) {
        value |= static_cast<uint32_t>(static_cast<unsigned char>(z[at + i])) << (8 * i);
    }
    return value;
}

size_t FindEnd(const std::string& z) {
    if (z.size() >= 22) {
        const size_t lowest = z.size() > 22 + 65535 ? z.size() - (22 + 65535) : 0;
        for (size_t at = z.size() - 21; at-- > lowest;) { // from size-22 down to lowest
            if (Le(z, at, 4) == kEndSignature) {
                return at;
            }
        }
    }
    throw std::runtime_error("The apworld is not a valid zip file.");
}

std::string Inflate(const std::string& z, size_t at, uint32_t method, uint32_t packed, uint32_t unpacked) {
    if (at + packed > z.size() || unpacked > kMaxManifestBytes) {
        throw std::runtime_error("The apworld manifest is damaged.");
    }
    if (method == 0) {
        return z.substr(at, packed);
    }
    if (method != 8) {
        throw std::runtime_error("The apworld uses an unsupported zip compression.");
    }
    std::string out(unpacked, '\0');
    z_stream zs;
    std::memset(&zs, 0, sizeof(zs));
    if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) {
        throw std::runtime_error("Could not start zlib.");
    }
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(z.data() + at));
    zs.avail_in = packed;
    zs.next_out = reinterpret_cast<Bytef*>(out.data());
    zs.avail_out = unpacked;
    const int rc = inflate(&zs, Z_FINISH);
    inflateEnd(&zs);
    if (rc != Z_STREAM_END) {
        throw std::runtime_error("The apworld manifest could not be decompressed.");
    }
    return out;
}

// The manifest is <package>/archipelago.json: one folder level, as Archipelago requires of an apworld.
bool IsManifestName(const std::string& name) {
    const std::string tail = "/archipelago.json";
    return name.size() > tail.size() && name.compare(name.size() - tail.size(), tail.size(), tail) == 0 &&
           std::count(name.begin(), name.end(), '/') == 1;
}

bool ReadFile(const fs::path& path, std::string* out) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    out->assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    return !file.bad();
}

fs::path PickApworld(const fs::path& dir) {
    std::error_code ec;
    const fs::path preferred = dir / "oot_soh.apworld";
    if (fs::is_regular_file(preferred, ec)) {
        return preferred;
    }
    std::vector<fs::path> found;
    for (const fs::directory_entry& entry : fs::directory_iterator(dir, ec)) {
        if (entry.is_regular_file(ec) && entry.path().extension() == ".apworld") {
            found.push_back(entry.path());
        }
    }
    std::sort(found.begin(), found.end());
    return found.empty() ? fs::path() : found.front();
}

} // namespace

bool ReadWorldManifest(const std::string& z, WorldManifest* out, std::string* error) {
    try {
        const size_t end = FindEnd(z);
        const uint32_t entries = Le(z, end + 10, 2);
        size_t at = Le(z, end + 16, 4);
        for (uint32_t i = 0; i < entries; ++i) {
            if (Le(z, at, 4) != kCentralSignature) {
                break;
            }
            const uint32_t method = Le(z, at + 10, 2);
            const uint32_t packed = Le(z, at + 20, 4);
            const uint32_t unpacked = Le(z, at + 24, 4);
            const uint32_t nameLength = Le(z, at + 28, 2);
            const uint32_t extraLength = Le(z, at + 30, 2);
            const uint32_t commentLength = Le(z, at + 32, 2);
            const size_t local = Le(z, at + 42, 4);
            if (at + 46 + nameLength > z.size()) {
                break;
            }
            const std::string name = z.substr(at + 46, nameLength);
            at += 46 + nameLength + extraLength + commentLength;
            if (!IsManifestName(name)) {
                continue;
            }
            if (Le(z, local, 4) != kLocalSignature) {
                throw std::runtime_error("The apworld is not a valid zip file.");
            }
            const size_t data = local + 30 + Le(z, local + 26, 2) + Le(z, local + 28, 2);
            const nlohmann::json manifest = nlohmann::json::parse(Inflate(z, data, method, packed, unpacked), nullptr, false);
            if (!manifest.is_object() || !manifest.contains("game") || !manifest.at("game").is_string() ||
                !manifest.contains("world_version") || !manifest.at("world_version").is_string()) {
                throw std::runtime_error("archipelago.json of the apworld has no game or world_version.");
            }
            out->game = manifest.at("game").get<std::string>();
            out->worldVersion = manifest.at("world_version").get<std::string>();
            out->module = name.substr(0, name.find('/'));
            return true;
        }
        throw std::runtime_error("The apworld has no <package>/archipelago.json.");
    } catch (const std::exception& e) {
        *error = e.what();
        return false;
    }
}

LoadedWorld LoadBundledWorld(const fs::path& archipeliaDir) {
    LoadedWorld world;
    const fs::path path = PickApworld(archipeliaDir);
    if (path.empty()) {
        world.error = "No .apworld file in " + archipeliaDir.string() + ".";
        return world;
    }
    world.path = path.string();
    std::string bytes;
    if (!ReadFile(path, &bytes) || bytes.empty()) {
        world.error = "Could not read " + world.path + ".";
        return world;
    }
    WorldManifest manifest;
    if (!ReadWorldManifest(bytes, &manifest, &world.error)) {
        return world;
    }
    world.file = MakeUploadFile(UploadKind::World, std::move(bytes));
    world.entry.game = manifest.game;
    world.entry.module = manifest.module;
    world.entry.worldVersion = manifest.worldVersion;
    world.entry.sha256 = world.file.sha256;
    world.entry.size = world.file.size;

    std::string bundleText;
    if (ReadFile(fs::path(world.path + ".sigstore.json"), &bundleText)) {
        nlohmann::json bundle = nlohmann::json::parse(bundleText, nullptr, false);
        if (bundle.is_object()) {
            world.entry.proofBundle = std::move(bundle);
            world.hasProof = true;
        } else {
            world.proofError = "The Sigstore bundle next to the apworld is not valid JSON.";
        }
    }
    world.found = true;
    return world;
}

} // namespace Archipelia::Lobby
