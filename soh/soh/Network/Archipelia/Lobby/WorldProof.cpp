#include "WorldProof.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>

#include <zlib.h>

namespace Archipelia::Lobby {

namespace {

namespace fs = std::filesystem;

constexpr const char* kBuildsManifestFile = "oot_soh.apworld.json";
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

// The builds manifest names its files; they must sit in the archipelia/ folder itself, never elsewhere.
bool IsPlainFileName(const std::string& name) {
    return !name.empty() && name != "." && name != ".." && name.find_first_of("/\\:") == std::string::npos;
}

// The build of the manifest for `archipelagoVersion`, null when there is none. `listed` gets the versions it has.
const nlohmann::json* FindBuild(const nlohmann::json& manifest, const std::string& archipelagoVersion,
                                std::string* listed) {
    const nlohmann::json* found = nullptr;
    if (!manifest.contains("builds") || !manifest.at("builds").is_array()) {
        return nullptr;
    }
    for (const nlohmann::json& build : manifest.at("builds")) {
        if (!build.is_object() || !build.contains("archipelagoVersion") || !build.at("archipelagoVersion").is_string()) {
            continue;
        }
        const std::string version = build.at("archipelagoVersion").get<std::string>();
        *listed += (listed->empty() ? "" : ", ") + version;
        if (found == nullptr && version == archipelagoVersion) {
            found = &build;
        }
    }
    return found;
}

std::string StringField(const nlohmann::json& object, const char* key) {
    return object.contains(key) && object.at(key).is_string() ? object.at(key).get<std::string>() : std::string();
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

LoadedWorld LoadBundledWorld(const fs::path& archipeliaDir, const std::string& archipelagoVersion) {
    LoadedWorld world;
    const fs::path indexPath = archipeliaDir / kBuildsManifestFile;
    std::string indexText;
    if (!ReadFile(indexPath, &indexText) || indexText.empty()) {
        world.error = std::string("The builds manifest ") + kBuildsManifestFile + " is missing from " +
                      archipeliaDir.string() + ". Reinstall the game or its archipelia folder.";
        return world;
    }
    const nlohmann::json index = nlohmann::json::parse(indexText, nullptr, false);
    if (!index.is_object()) {
        world.error = std::string("The builds manifest ") + kBuildsManifestFile + " is not valid JSON.";
        return world;
    }
    std::string listed;
    const nlohmann::json* build = FindBuild(index, archipelagoVersion, &listed);
    if (build == nullptr) {
        world.error = "The builds manifest has no apworld for Archipelago " + archipelagoVersion + " (it lists: " +
                      (listed.empty() ? "nothing" : listed) + ").";
        return world;
    }
    const std::string fileName = StringField(*build, "file");
    const std::string wantedSha = StringField(*build, "sha256");
    const std::string bundleName = StringField(*build, "bundle");
    if (!IsPlainFileName(fileName) || wantedSha.empty() || (!bundleName.empty() && !IsPlainFileName(bundleName))) {
        world.error = std::string("The builds manifest entry for Archipelago ") + archipelagoVersion +
                      " has no usable file or sha256.";
        return world;
    }

    const fs::path path = archipeliaDir / fileName;
    world.path = path.string();
    std::string bytes;
    if (!ReadFile(path, &bytes) || bytes.empty()) {
        world.error = "The apworld " + fileName + " named by the builds manifest is missing from " +
                      archipeliaDir.string() + ".";
        return world;
    }
    if (Sha256Hex(bytes.data(), bytes.size()) != wantedSha) {
        world.error = "The apworld " + fileName + " does not match the sha256 of the builds manifest. Reinstall it.";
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
    // No bundle file = no proof: the world is unlisted (the lobby may still take it with allowUnlisted).
    if (!bundleName.empty() && ReadFile(archipeliaDir / bundleName, &bundleText)) {
        nlohmann::json bundle = nlohmann::json::parse(bundleText, nullptr, false);
        if (bundle.is_object()) {
            world.entry.proofBundle = std::move(bundle);
            world.hasProof = true;
        } else {
            world.proofError = "The Sigstore bundle " + bundleName + " is not valid JSON.";
        }
    }
    world.found = true;
    return world;
}

} // namespace Archipelia::Lobby
