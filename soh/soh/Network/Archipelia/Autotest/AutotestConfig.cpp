// Archipelia autotest: config file (docs/archipelia/AUTOTEST.md, "Config"). Written by the harness, read once at boot.
#include "Autotest.h"

#include <fstream>
#include <sstream>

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
    if (config->mode == "lobby" && (config->lobbyAddress.empty() || config->lobbyCode.empty())) {
        return Fail(error, "lobby.address and lobby.code are required in lobby mode");
    }
    if (config->mode == "server" && config->serverAddress.empty()) {
        return Fail(error, "server.address is required in server mode");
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
