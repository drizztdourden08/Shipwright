#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN // keep winsock.h out, asio needs winsock2.h
#endif
#endif

#include "ApDataPackageStore.h"

#include <apclient.hpp>

#include <fstream>
#include <string>
#include <utility>

#include <spdlog/spdlog.h>

// Archipelia: apclientpp asks the store for each played game right after RoomInfo (load, compared with the checksum
// the server announces) and saves every package it downloads. With a hit the download is skipped.

namespace Archipelia {

namespace {
class FileDataPackageStore final : public APDataPackageStore {
  public:
    explicit FileDataPackageStore(std::filesystem::path dir) : mDir(std::move(dir)) {
    }

    bool load(const std::string& game, const std::string& checksum, nlohmann::json& data) override {
        const std::filesystem::path path = PathFor(game, checksum);
        if (path.empty()) {
            return false;
        }
        try {
            std::ifstream file(path, std::ios::binary);
            if (file.fail()) {
                return false; // not cached yet
            }
            data = nlohmann::json::parse(file);
            return true;
        } catch (const std::exception& e) {
            SPDLOG_WARN("[Archipelia] unreadable data package cache {}: {}", path.string(), e.what());
            return false;
        }
    }

    bool save(const std::string& game, const nlohmann::json& data) override {
        if (!data.is_object()) {
            return false;
        }
        const auto it = data.find("checksum");
        const std::string checksum = it != data.end() && it->is_string() ? it->get<std::string>() : std::string();
        const std::filesystem::path path = PathFor(game, checksum);
        if (path.empty()) {
            return false;
        }
        try {
            std::error_code ec;
            std::filesystem::create_directories(path.parent_path(), ec);
            if (ec) {
                SPDLOG_WARN("[Archipelia] cannot create {}: {}", path.parent_path().string(), ec.message());
                return false;
            }
            std::filesystem::path temp = path;
            temp += ".tmp";
            {
                std::ofstream file(temp, std::ios::binary);
                file << data.dump();
                if (!file) {
                    return false;
                }
            }
            std::filesystem::rename(temp, path, ec); // atomic enough: a half written file is never read back
            return !ec;
        } catch (const std::exception& e) {
            SPDLOG_WARN("[Archipelia] cannot save the data package of {}: {}", game, e.what());
            return false;
        }
    }

  private:
    static std::string Safe(const std::string& text) {
        std::string out = text;
        for (char& c : out) {
            const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' ||
                            c == '_' || c == '.' || c == ' ';
            if (!ok) {
                c = '_';
            }
        }
        return out;
    }

    std::filesystem::path PathFor(const std::string& game, const std::string& checksum) const {
        const std::string safeGame = Safe(game);
        if (safeGame.empty() || safeGame.front() == '.') {
            return {};
        }
        if (checksum.empty()) {
            return mDir / (safeGame + ".json"); // servers before 0.4 announce no checksum
        }
        return mDir / safeGame / (Safe(checksum) + ".json");
    }

    std::filesystem::path mDir;
};
} // namespace

std::unique_ptr<::APDataPackageStore> MakeApDataPackageStore(const std::filesystem::path& dir) {
    return std::make_unique<FileDataPackageStore>(dir);
}

} // namespace Archipelia
