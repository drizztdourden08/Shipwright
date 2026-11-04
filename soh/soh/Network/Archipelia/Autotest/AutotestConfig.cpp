// Archipelia autotest: config file (docs/archipelia/AUTOTEST.md, "Config"). Written by the harness, read once at boot.
#include "Autotest.h"

#include <chrono>
#include <fstream>
#include <sstream>
#include <thread>

#include <spdlog/spdlog.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Archipelia::Autotest {

namespace {

std::string StringAt(const Json& object, const char* key, const std::string& fallback = std::string()) {
    if (!object.is_object()) {
        return fallback;
    }
    const auto it = object.find(key);
    return it != object.end() && it->is_string() ? it->get<std::string>() : fallback;
}

int IntAt(const Json& object, const char* key, int fallback) {
    if (!object.is_object()) {
        return fallback;
    }
    const auto it = object.find(key);
    return it != object.end() && it->is_number_integer() ? it->get<int>() : fallback;
}

bool Fail(std::string* error, const std::string& message) {
    if (error != nullptr) {
        *error = message;
    }
    return false;
}

} // namespace

std::filesystem::path Utf8Path(const std::string& text) {
    const std::u8string utf8(reinterpret_cast<const char8_t*>(text.data()), text.size());
    return std::filesystem::path(utf8);
}

std::string PathText(const std::filesystem::path& path) {
    const std::u8string utf8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
}

bool ReadTextFile(const std::filesystem::path& file, std::string* text) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return false;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    *text = buffer.str();
    return true;
}

bool WriteFileAtomic(const std::filesystem::path& file, const std::string& text) {
    constexpr int kAttempts = 10;
    constexpr std::chrono::milliseconds kDelay(25);
    try {
        std::filesystem::path temp = file;
        temp += ".temp";
        {
            std::ofstream out(temp, std::ios::binary | std::ios::trunc);
            out.write(text.data(), static_cast<std::streamsize>(text.size()));
            out.flush();
            if (!out) {
                SPDLOG_WARN("[Archipelia] autotest: cannot write {}", PathText(temp));
                return false;
            }
        }
        std::string lastError;
        for (int attempt = 0; attempt < kAttempts; attempt++) {
#ifdef _WIN32
            // Fails with ERROR_ACCESS_DENIED / ERROR_SHARING_VIOLATION while a reader has the target open without
            // FILE_SHARE_DELETE; the reader lets go within moments, so wait and try again.
            if (MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0) {
                return true;
            }
            lastError = "error " + std::to_string(GetLastError());
#else
            std::error_code ec;
            std::filesystem::rename(temp, file, ec);
            if (!ec) {
                return true;
            }
            lastError = ec.message();
#endif
            if (attempt + 1 < kAttempts) {
                std::this_thread::sleep_for(kDelay);
            }
        }
        SPDLOG_WARN("[Archipelia] autotest: cannot replace {} after {} tries ({}); next write tries again",
                    PathText(file), kAttempts, lastError);
        std::error_code ec;
        std::filesystem::remove(temp, ec);
    } catch (const std::exception& e) {
        SPDLOG_WARN("[Archipelia] autotest: writing {} failed: {}", PathText(file), e.what());
    }
    return false;
}

bool LoadConfig(const std::filesystem::path& file, Config* config, std::string* error) {
    std::string text;
    if (!ReadTextFile(file, &text)) {
        return Fail(error, "cannot read the autotest config " + PathText(file));
    }
    const Json root = Json::parse(text, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        return Fail(error, "the autotest config is not a JSON object");
    }

    config->mode = StringAt(root, "mode", "lobby");
    const Json lobby = root.value("lobby", Json::object());
    config->lobbyAddress = StringAt(lobby, "address");
    config->lobbyCode = StringAt(lobby, "code");
    config->lobbyJoinToken = StringAt(lobby, "joinToken");
    const auto lobbyAuto = lobby.find("auto");
    config->lobbyAuto = lobbyAuto != lobby.end() && lobbyAuto->is_boolean() && lobbyAuto->get<bool>();
    config->lobbyLocalPort = IntAt(lobby, "localPort", 0);
    config->displayName = StringAt(lobby, "displayName");
    const Json server = root.value("server", Json::object());
    config->serverAddress = StringAt(server, "address");
    config->serverPassword = StringAt(server, "password");
    config->slot = StringAt(root, "slot");
    const Json options = root.value("options", Json::object());
    config->preset = StringAt(options, "preset");
    if (options.is_object() && options.contains("values") && options["values"].is_object()) {
        config->values = options["values"];
    }
    config->saveSlot = IntAt(root, "saveSlot", 1);
    config->resultPath = Utf8Path(StringAt(root, "resultPath"));
    config->commandPath = Utf8Path(StringAt(root, "commandPath"));
    config->timeoutSeconds = IntAt(root, "timeoutSeconds", 600);
    const auto deathLink = root.find("deathLink");
    config->deathLink = deathLink != root.end() && deathLink->is_boolean() && deathLink->get<bool>();
    const auto holdJoin = root.find("holdJoin");
    config->holdJoin = holdJoin != root.end() && holdJoin->is_boolean() && holdJoin->get<bool>();
    config->fileSelect = StringAt(root, "fileSelect", "direct");
    const std::string importYaml = StringAt(root, "importYaml");
    if (!importYaml.empty()) {
        config->importYaml = Utf8Path(importYaml);
    }
    const Json window = root.value("window", Json::object());
    config->windowWidth = IntAt(window, "width", 0);
    config->windowHeight = IntAt(window, "height", 0);
    if (root.contains("watchItems") && root["watchItems"].is_array()) {
        for (const Json& item : root["watchItems"]) {
            if (item.is_string()) {
                config->watchItems.push_back(item.get<std::string>());
            }
        }
    }

    // The result path comes first: without it the harness cannot even read why the rest failed.
    if (config->resultPath.empty()) {
        return Fail(error, "resultPath is missing");
    }
    if (config->mode != "lobby" && config->mode != "server") {
        return Fail(error, "mode must be \"lobby\" or \"server\", not \"" + config->mode + "\"");
    }
    if (config->slot.empty()) {
        return Fail(error, "slot is missing");
    }
    if (config->mode == "lobby") {
        const int ways = (config->lobbyCode.empty() ? 0 : 1) + (config->lobbyJoinToken.empty() ? 0 : 1) +
                         (config->lobbyAuto ? 1 : 0);
        if (config->lobbyAddress.empty() || ways != 1) {
            return Fail(error, "lobby mode needs lobby.address and exactly one of lobby.code, lobby.joinToken or "
                               "lobby.auto: true");
        }
    }
    if (config->mode == "server" && config->serverAddress.empty()) {
        return Fail(error, "server.address is required in server mode");
    }
    if (config->fileSelect != "direct" && config->fileSelect != "human") {
        return Fail(error, "fileSelect must be \"direct\" or \"human\", not \"" + config->fileSelect + "\"");
    }
    if (config->saveSlot < 1 || config->saveSlot > 3) {
        return Fail(error, "saveSlot must be 1, 2 or 3");
    }
    if (config->timeoutSeconds <= 0) {
        config->timeoutSeconds = 600;
    }
    return true;
}

} // namespace Archipelia::Autotest
