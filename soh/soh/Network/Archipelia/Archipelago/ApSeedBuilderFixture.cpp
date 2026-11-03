// Archipelia: snapshot JSON fixtures and the debug console command that builds a seed from one.
//
// "ap_build_fixture <file>" reads a snapshot JSON (the field names of ApSnapshot, see tests/archipelia/fixtures) and
// runs ApSeedBuilder::Build on it, so the builder, the foreign items and the hints run without an Archipelago server.
// The result is the pending seed: create a new file to play it, exactly as after a real connect.

#include "ApSeedBuilder.h"

#include <fstream>
#include <memory>

#include <spdlog/spdlog.h>

#include "soh/ShipInit.hpp"

#define Path _Path
#define PATH_HACK
#include <ship/Context.h>
#include <ship/window/Window.h>
#undef PATH_HACK
#undef Path

namespace Archipelia {
namespace ApSeedBuilder {

namespace {

using nlohmann::json;

std::string Text(const json& object, const char* key) {
    const auto it = object.find(key);
    return it != object.end() && it->is_string() ? it->get<std::string>() : std::string();
}

int64_t Number(const json& object, const char* key, int64_t fallback = 0) {
    const auto it = object.find(key);
    return it != object.end() && it->is_number() ? it->get<int64_t>() : fallback;
}

ApGroupMap ReadGroups(const json& groups) {
    ApGroupMap out;
    if (groups.is_object()) {
        for (const auto& [name, members] : groups.items()) {
            out[name] = members.get<std::vector<std::string>>();
        }
    }
    return out;
}

} // namespace

bool LoadSnapshotFromJson(const json& root, ApSnapshot* out, std::string* error) {
    try {
        if (!root.is_object() || !root.contains("slotData") || !root["slotData"].is_object()) {
            throw std::runtime_error("the fixture needs an object with a slotData object");
        }
        ApSnapshot snapshot;
        snapshot.uri = Text(root, "uri");
        snapshot.slotName = Text(root, "slotName");
        snapshot.alias = Text(root, "alias");
        snapshot.roomSeed = Text(root, "roomSeed");
        snapshot.team = static_cast<int>(Number(root, "team", 0));
        snapshot.slot = static_cast<int>(Number(root, "slot", 1));
        snapshot.slotData = root["slotData"];

        for (const json& player : root.value("players", json::array())) {
            snapshot.players.push_back({ static_cast<int>(Number(player, "slot")), Text(player, "alias"),
                                         Text(player, "name"), Text(player, "game") });
        }
        for (const auto& [locationName, entry] : root.value("scouts", json::object()).items()) {
            ApScout scout;
            scout.locationName = locationName;
            scout.locationId = Number(entry, "locationId");
            scout.itemId = Number(entry, "itemId");
            scout.itemName = Text(entry, "itemName");
            scout.itemGame = Text(entry, "itemGame");
            scout.player = static_cast<int>(Number(entry, "player", snapshot.slot));
            scout.playerName = Text(entry, "playerName");
            scout.flags = static_cast<unsigned>(Number(entry, "flags"));
            snapshot.scouts[locationName] = scout;
        }
        for (const json& name : root.value("checkedLocations", json::array())) {
            snapshot.checkedLocations.insert(name.get<std::string>());
        }
        for (const json& name : root.value("missingLocations", json::array())) {
            snapshot.missingLocations.insert(name.get<std::string>());
        }
        for (const auto& [game, groups] : root.value("itemGroups", json::object()).items()) {
            snapshot.itemGroups[game] = ReadGroups(groups);
        }
        for (const auto& [game, groups] : root.value("locationGroups", json::object()).items()) {
            snapshot.locationGroups[game] = ReadGroups(groups);
        }
        for (const auto& [hintName, targets] : root.value("staticHints", json::object()).items()) {
            for (const json& target : targets) {
                snapshot.staticHints[hintName].push_back({ static_cast<int>(Number(target, "player")),
                                                           Text(target, "playerName"), Text(target, "game"),
                                                           Number(target, "locationId"),
                                                           Text(target, "locationName") });
            }
        }
        snapshot.ready = true;
        *out = std::move(snapshot);
        return true;
    } catch (const std::exception& e) {
        if (error != nullptr) {
            *error = std::string("bad snapshot fixture: ") + e.what();
        }
        return false;
    }
}

bool LoadSnapshotFromFile(const std::string& path, ApSnapshot* out, std::string* error) {
    std::ifstream stream(path);
    if (!stream) {
        if (error != nullptr) {
            *error = "cannot open " + path;
        }
        return false;
    }
    json root;
    try {
        stream >> root;
    } catch (const std::exception& e) {
        if (error != nullptr) {
            *error = path + " is not valid JSON: " + e.what();
        }
        return false;
    }
    return LoadSnapshotFromJson(root, out, error);
}

namespace {

// Console handlers return 0 on success, like the other debug commands.
bool BuildFixtureHandler([[maybe_unused]] std::shared_ptr<Ship::Console> console, const std::vector<std::string>& args,
                         std::string* output) {
    std::string message;
    ApSnapshot snapshot;
    if (args.size() < 2) {
        message = "usage: ap_build_fixture <snapshot.json>";
    } else if (LoadSnapshotFromFile(args[1], &snapshot, &message) && Build(snapshot, &message)) {
        message = "[Archipelia] seed built from " + args[1] + ", create a new file to play it";
        if (output != nullptr) {
            *output = message;
        }
        SPDLOG_INFO("{}", message);
        return 0;
    }
    if (output != nullptr) {
        *output = message;
    }
    SPDLOG_ERROR("[Archipelia] ap_build_fixture: {}", message);
    return 1;
}

} // namespace

void RegisterFixtureCommand() {
    static bool registered = false; // ShipInit functions run again when settings change
    const auto console = Ship::Context::GetRawInstance()->GetConsole();
    if (registered || console == nullptr) {
        return;
    }
    registered = true;
    console->AddCommand(
        "ap_build_fixture", { BuildFixtureHandler,
                              "Builds an Archipelia seed from a snapshot JSON fixture, without a server.",
                              {
                                  { "file", Ship::ArgumentType::TEXT },
                              } });
}

static RegisterShipInitFunc sRegisterFixtureCommand(RegisterFixtureCommand);

} // namespace ApSeedBuilder
} // namespace Archipelia
