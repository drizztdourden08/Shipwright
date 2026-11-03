#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN // keep winsock.h out, asio needs winsock2.h
#endif
#endif

#include "ApClient.h"

#include <apclient.hpp>

// Archipelia: init data half of ApClient. After a slot connects, the hint list and the item/location name groups are
// fetched in one Get, the static hints are parsed from slot data, all our locations are scouted, and the snapshot
// becomes ready.

namespace Archipelia {

namespace {
constexpr const char* kItemGroupsKey = "_read_item_name_groups_";
constexpr const char* kLocationGroupsKey = "_read_location_name_groups_";

ApGroupMap ParseGroups(const nlohmann::json& value) {
    try {
        return value.is_object() ? value.get<ApGroupMap>() : ApGroupMap{};
    } catch (const std::exception&) {
        return {};
    }
}
} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Init data: hints, groups, static hints, scouts
// ---------------------------------------------------------------------------------------------------------------------

void ApClient::RequestInitData() {
    std::set<std::string> games = { kApGameName };
    for (const ApPlayer& player : mSnapshot.players) {
        if (!player.game.empty() && player.game != "Archipelago") {
            games.insert(player.game);
        }
    }
    std::list<std::string> keys = { HintsKey() };
    for (const std::string& game : games) {
        keys.push_back(kItemGroupsKey + game);
        keys.push_back(kLocationGroupsKey + game);
    }
    mClient->Get(keys);
}

void ApClient::OnRetrieved(const std::map<std::string, nlohmann::json>& keys) {
    const std::string itemPrefix = kItemGroupsKey;
    const std::string locationPrefix = kLocationGroupsKey;
    bool sawGroups = false;
    for (const auto& pair : keys) {
        const std::string& key = pair.first;
        if (key == HintsKey()) {
            ParseHints(pair.second);
        } else if (key.rfind(itemPrefix, 0) == 0) {
            mSnapshot.itemGroups[key.substr(itemPrefix.size())] = ParseGroups(pair.second);
            sawGroups = true;
        } else if (key.rfind(locationPrefix, 0) == 0) {
            mSnapshot.locationGroups[key.substr(locationPrefix.size())] = ParseGroups(pair.second);
            sawGroups = true;
        }
    }
    if (sawGroups && !mGroupsReceived && mState == ApState::SlotConnected) {
        mGroupsReceived = true;
        ParseStaticHints();
        if (mState == ApState::SlotConnected) {
            StartScouts();
        }
    }
}

void ApClient::ParseStaticHints() {
    mSnapshot.staticHints.clear();
    const nlohmann::json hints = mSnapshot.slotData.value("static_hints", nlohmann::json());
    if (hints.is_null()) {
        AddConsoleMessage("The slot data has no static_hints, foreign hints are off.");
        return;
    }
    try {
        for (auto it = hints.begin(); it != hints.end(); ++it) {
            std::vector<ApStaticHintTarget> targets;
            for (const nlohmann::json& pair : it.value()) {
                ApStaticHintTarget target;
                target.player = pair.at(0).get<int>();
                target.locationId = pair.at(1).get<int64_t>();
                target.playerName = mClient->get_player_alias(target.player);
                target.game = mClient->get_player_game(target.player);
                target.locationName = mClient->get_location_name(target.locationId, target.game);
                targets.push_back(std::move(target));
            }
            mSnapshot.staticHints[it.key()] = std::move(targets);
        }
    } catch (const std::exception& e) {
        Fail(std::string("Unable to parse the static hints of the slot data: ") + e.what());
    }
}

void ApClient::StartScouts() {
    std::list<int64_t> ids;
    for (const auto& pair : mLocationIds) {
        ids.push_back(pair.second);
    }
    if (ids.empty()) {
        OnScouted({});
        return;
    }
    mClient->LocationScouts(ids);
}

void ApClient::OnScouted(std::vector<ApScout>&& scouts) {
    if (mState != ApState::SlotConnected) {
        return;
    }
    for (ApScout& scout : scouts) {
        mSnapshot.scouts[scout.locationName] = std::move(scout);
    }
    mSnapshot.ready = true;
    mState = ApState::Ready;
    AddConsoleMessage("Room data received (" + std::to_string(mSnapshot.scouts.size()) +
                      " locations). Create a Randomizer file to play this slot.");
    if (mBridge.onSnapshotReady) {
        mBridge.onSnapshotReady();
    }
}

void ApClient::ParseHints(const nlohmann::json& hints) {
    if (!hints.is_array()) {
        return;
    }
    std::vector<ApHint> parsed;
    for (const nlohmann::json& data : hints) {
        ApHint hint;
        hint.index = static_cast<int>(parsed.size());
        hint.receivingPlayer = data.value("receiving_player", 0);
        hint.findingPlayer = data.value("finding_player", 0);
        hint.receivingName = mClient->get_player_alias(hint.receivingPlayer);
        hint.findingName = mClient->get_player_alias(hint.findingPlayer);
        hint.locationId = data.value("location", static_cast<int64_t>(0));
        hint.locationName = mClient->get_location_name(hint.locationId, mClient->get_player_game(hint.findingPlayer));
        hint.itemName = mClient->get_item_name(data.value("item", static_cast<int64_t>(0)),
                                               mClient->get_player_game(hint.receivingPlayer));
        hint.entrance = data.value("entrance", std::string());
        hint.itemFlags = data.value("item_flags", 0U);
        hint.found = data.value("found", false);
        hint.status = static_cast<ApHintStatus>(data.value("status", 0));
        hint.weReceive = hint.receivingPlayer == mSnapshot.slot;
        hint.weFind = hint.findingPlayer == mSnapshot.slot;
        parsed.push_back(std::move(hint));
    }
    mHints = std::move(parsed);
    mHintsSerial++;
}

} // namespace Archipelia
