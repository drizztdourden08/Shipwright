#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN // keep winsock.h out, asio needs winsock2.h
#endif
#endif

#include "ApClient.h"

#include <apclient.hpp>

#include <algorithm>
#include <cstdio>

#include <spdlog/spdlog.h>

// Archipelia: server -> client half of ApClient. The apclientpp callbacks are installed by RegisterApClientHandlers,
// they convert apclientpp types to the plain types of ApInterfaces.h and call the On* members. Protocol flow after a
// slot connects: version check, hint list + item/location groups in one Get, static hints from slot data, scout all
// our locations, then the snapshot is ready.

namespace Archipelia {

namespace {
ApTextColor ColorFromName(const std::string& name) {
    static const std::map<std::string, ApTextColor> colors = {
        { "red", ApTextColor::Red },         { "green", ApTextColor::Green },   { "yellow", ApTextColor::Yellow },
        { "blue", ApTextColor::Blue },       { "magenta", ApTextColor::Magenta }, { "cyan", ApTextColor::Cyan },
        { "white", ApTextColor::White },     { "gray", ApTextColor::Gray },     { "grey", ApTextColor::Gray },
        { "black", ApTextColor::Gray },      { "plum", ApTextColor::Plum },     { "slateblue", ApTextColor::SlateBlue },
        { "salmon", ApTextColor::Salmon },
    };
    const auto it = colors.find(name);
    return it == colors.end() ? ApTextColor::White : it->second;
}

ApTextColor ItemColor(unsigned flags) {
    if (flags & AP_FLAG_PROGRESSION) {
        return ApTextColor::Plum;
    }
    if (flags & AP_FLAG_USEFUL) {
        return ApTextColor::SlateBlue;
    }
    return (flags & AP_FLAG_TRAP) ? ApTextColor::Salmon : ApTextColor::Cyan;
}

ApTextColor HintStatusColor(unsigned status) {
    switch (static_cast<ApHintStatus>(status)) {
        case ApHintStatus::Found:
            return ApTextColor::Green;
        case ApHintStatus::Unspecified:
            return ApTextColor::Gray;
        case ApHintStatus::NoPriority:
            return ApTextColor::SlateBlue;
        case ApHintStatus::Avoid:
            return ApTextColor::Salmon;
        case ApHintStatus::Priority:
            return ApTextColor::Plum;
    }
    return ApTextColor::Red; // unknown status
}

ApConsoleLine ToConsoleLine(const APClient& client, const APClient::PrintJSONArgs& args) {
    const int ours = client.get_player_number();
    ApConsoleLine line;
    line.sender = args.slot ? *args.slot : -1;
    line.receiving = args.receiving ? *args.receiving : -1;
    // "Limit console to my player": server text always shows, chat only from us, item lines only when we receive.
    line.concernsUs = !((args.slot && (*args.slot <= 0 || *args.slot != ours)) ||
                        (args.receiving && *args.receiving != ours));
    for (const APClient::TextNode& node : args.data) {
        ApTextNode out;
        if (node.type == "player_id") {
            const int id = std::stoi(node.text);
            out.text = client.get_player_alias(id);
            out.color = id == ours ? ApTextColor::Magenta : ApTextColor::Yellow;
        } else if (node.type == "item_id") {
            out.text = client.get_item_name(std::stoll(node.text), client.get_player_game(node.player));
            out.color = ItemColor(node.flags);
        } else if (node.type == "location_id") {
            out.text = client.get_location_name(std::stoll(node.text), client.get_player_game(node.player));
            out.color = ApTextColor::Blue;
        } else if (node.type == "hint_status") {
            out.text = node.text;
            out.color = HintStatusColor(node.hintStatus);
        } else {
            out.text = node.text;
            out.color = node.color.empty() ? ApTextColor::White : ColorFromName(node.color);
        }
        line.nodes.push_back(std::move(out));
    }
    return line;
}

std::string RefusalText(const std::string& code) {
    static const std::map<std::string, std::string> texts = {
        { "InvalidSlot", "The slot name is not part of this room." },
        { "InvalidGame", "That slot is not a Ship of Harkinian slot." },
        { "InvalidPassword", "Wrong room password." },
        { "IncompatibleVersion", "The server does not accept this client version." },
        { "InvalidItemsHandling", "The server refused the item handling mode." },
    };
    const auto it = texts.find(code);
    return it == texts.end() ? code : it->second;
}
} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// apclientpp callbacks
// ---------------------------------------------------------------------------------------------------------------------

void RegisterApClientHandlers(ApClient& self) {
    APClient& client = *self.mClient;
    ApClient* me = &self;

    client.set_socket_connected_handler([me]() { me->mRetries = 0; });
    client.set_socket_error_handler([me](const std::string& message) { me->OnSocketError(message); });
    client.set_socket_disconnected_handler([me]() { me->OnSocketDisconnected(); });
    client.set_room_info_handler([me]() { me->OnRoomInfo(); });
    client.set_slot_refused_handler([me](const std::list<std::string>& codes) {
        me->OnSlotRefused(std::vector<std::string>(codes.begin(), codes.end()));
    });
    client.set_slot_connected_handler([me](const nlohmann::json& slotData) { me->OnSlotConnected(slotData); });

    client.set_items_received_handler([me](const std::list<APClient::NetworkItem>& items) {
        if (!me->mBridge.onItemsReceived) {
            return;
        }
        std::vector<ApReceivedItem> received;
        for (const APClient::NetworkItem& item : items) {
            ApReceivedItem out;
            out.index = item.index;
            out.itemId = item.item;
            out.itemName = me->mClient->get_item_name(item.item, kApGameName);
            out.player = item.player;
            out.playerName = me->mClient->get_player_alias(item.player);
            out.locationName = me->mClient->get_location_name(item.location, me->mClient->get_player_game(item.player));
            out.flags = item.flags;
            received.push_back(std::move(out));
        }
        me->mBridge.onItemsReceived(received);
    });

    client.set_location_info_handler([me](const std::list<APClient::NetworkItem>& items) {
        std::vector<ApScout> scouts;
        for (const APClient::NetworkItem& item : items) {
            ApScout out;
            out.locationId = item.location;
            out.locationName = me->mClient->get_location_name(item.location, kApGameName);
            out.itemId = item.item;
            out.itemGame = me->mClient->get_player_game(item.player);
            out.itemName = me->mClient->get_item_name(item.item, out.itemGame);
            out.player = item.player;
            out.playerName = me->mClient->get_player_alias(item.player);
            out.flags = item.flags;
            scouts.push_back(std::move(out));
        }
        me->OnScouted(std::move(scouts));
    });

    client.set_location_checked_handler([me](const std::list<int64_t>& ids) {
        std::vector<std::string> names;
        for (const int64_t id : ids) {
            names.push_back(me->mClient->get_location_name(id, kApGameName));
        }
        me->OnLocationsChecked(names);
    });

    client.set_print_handler([me](const std::string& text) { me->AddConsoleMessage(text, ApTextColor::White); });
    client.set_print_json_handler([me](const APClient::PrintJSONArgs& args) {
        me->PushConsole(ToConsoleLine(*me->mClient, args));
    });
    client.set_bounced_handler([me](const nlohmann::json& packet) { me->OnBounced(packet); });
    client.set_retrieved_handler([me](const std::map<std::string, nlohmann::json>& keys) { me->OnRetrieved(keys); });
    client.set_set_reply_handler([me](const nlohmann::json& command) {
        if (command.value("key", std::string()) == me->HintsKey()) {
            me->ParseHints(command["value"]);
        }
    });
}

// ---------------------------------------------------------------------------------------------------------------------
// Connection events
// ---------------------------------------------------------------------------------------------------------------------

void ApClient::OnSocketError(const std::string& message) {
    if (mState == ApState::Failed) {
        return; // already giving up, the teardown happens after this poll
    }
    mRetries++;
    if (mRetries >= kApMaxRetries) {
        Fail("Could not connect to " + mUri + " after several tries. Are the address and port correct? (" + message +
             ")");
        return;
    }
    AddConsoleMessage(message, ApTextColor::Error);
}

void ApClient::OnSocketDisconnected() {
    if (mState == ApState::Failed || mState == ApState::Disconnected) {
        return;
    }
    mState = ApState::Connecting; // apclientpp reconnects on its own, the next RoomInfo logs the slot in again
    AddConsoleMessage("Lost the connection to the server, trying to reconnect...", ApTextColor::Error);
    if (mBridge.onDisconnected) {
        mBridge.onDisconnected();
    }
}

void ApClient::OnRoomInfo() {
    // apclientpp calls this before it checks its cache and sends GetDataPackage, so the package is not there yet and
    // is_data_package_valid() is stale. ConnectSlot is sent by Poll once the package is complete (ConnectSlotWhenReady),
    // otherwise Connected arrives before DataPackage and every name lookup answers "Unknown".
    mAwaitingDataPackage = true;
    mDataPackageWaitStartMs = NowMs();
}

void ApClient::OnSlotRefused(const std::vector<std::string>& codes) {
    std::string text = "The server refused the slot:";
    for (const std::string& code : codes) {
        text += " " + RefusalText(code);
    }
    Fail(text);
}

bool ApClient::CheckVersion(const nlohmann::json& slotData, std::string* error) const {
    int major = 0;
    int minor = 0;
    const bool hasVersion = slotData.is_object() && slotData.contains("apworld_version") &&
                            slotData["apworld_version"].is_string() &&
                            std::sscanf(slotData["apworld_version"].get<std::string>().c_str(), "%d.%d", &major,
                                        &minor) == 2;
    if (!hasVersion) {
        *error = "The slot data has no apworld_version. Was the multiworld generated with the oot_soh APWorld?";
        return false;
    }
    if (major != kApWorldMajor || minor != kApWorldMinor) {
        *error = "This client supports APWorld " + std::to_string(kApWorldMajor) + "." + std::to_string(kApWorldMinor) +
                 ".x but the room was generated with " + std::to_string(major) + "." + std::to_string(minor) +
                 ".x. Use a client that matches the APWorld.";
        return false;
    }
    return true;
}

void ApClient::OnSlotConnected(const nlohmann::json& slotData) {
    std::string error;
    if (!CheckVersion(slotData, &error)) {
        Fail(error);
        return;
    }
    const APClient& client = *mClient;
    const std::string seed = client.get_seed();
    const int team = client.get_team_number();
    const int slot = client.get_player_number();
    if (mBridge.onSlotConnected && !mBridge.onSlotConnected(seed, mSlotName, team, slot)) {
        Fail("This save belongs to a different room or slot than the one you connected to.");
        return;
    }

    const bool sameRoom = mSnapshot.ready && mSnapshot.roomSeed == seed && mSnapshot.team == team &&
                          mSnapshot.slot == slot;
    if (!sameRoom) {
        ResetSnapshot();
    }
    mSnapshot.uri = mUri;
    mSnapshot.slotName = mSlotName;
    mSnapshot.roomSeed = seed;
    mSnapshot.team = team;
    mSnapshot.slot = slot;
    mSnapshot.alias = client.get_player_alias(slot);
    mSnapshot.slotData = slotData;
    mSnapshot.players.clear();
    for (const APClient::NetworkPlayer& player : client.get_players()) {
        if (player.team == team) {
            const std::string& game = client.get_player_game(player.slot);
            mSnapshot.players.push_back({ player.slot, player.alias, player.name, game });
        }
    }

    mSnapshot.checkedLocations.clear();
    mSnapshot.missingLocations.clear();
    for (const int64_t id : client.get_checked_locations()) {
        const std::string name = client.get_location_name(id, kApGameName);
        mLocationIds[name] = id;
        mSnapshot.checkedLocations.insert(name);
    }
    for (const int64_t id : client.get_missing_locations()) {
        const std::string name = client.get_location_name(id, kApGameName);
        mLocationIds[name] = id;
        mSnapshot.missingLocations.insert(name);
    }
    if (mLocationIds.count("Unknown")) {
        // ConnectSlotWhenReady only connects once the package is complete, so it truly lacks our game
        Fail("The data package of the server is missing Ship of Harkinian locations.");
        return;
    }

    AddConsoleMessage("Connected as " + mSnapshot.alias + ".");
    mClient->SetNotify({ HintsKey() });
    if (sameRoom) {
        mState = ApState::Ready;
        mClient->Get({ HintsKey() });
    } else {
        mState = ApState::SlotConnected;
        RequestInitData();
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// In-room events
// ---------------------------------------------------------------------------------------------------------------------

void ApClient::OnLocationsChecked(const std::vector<std::string>& names) {
    std::vector<std::string> checked;
    for (const std::string& name : names) {
        if (name == "Unknown") {
            continue;
        }
        mSnapshot.missingLocations.erase(name);
        mSnapshot.checkedLocations.insert(name);
        checked.push_back(name);
    }
    if (!checked.empty() && mBridge.onLocationsChecked) {
        mBridge.onLocationsChecked(checked);
    }
}

void ApClient::OnBounced(const nlohmann::json& packet) {
    if (!mDeathLink || !packet.contains("tags") ||
        std::find(packet["tags"].begin(), packet["tags"].end(), "DeathLink") == packet["tags"].end()) {
        return;
    }
    const nlohmann::json data = packet.value("data", nlohmann::json::object());
    const std::string source = data.value("source", std::string());
    if (source == mSlotName) {
        return; // our own bounce
    }
    const std::string cause = data.value("cause", std::string());
    mLastDeathMs = NowMs();
    AddConsoleMessage("DeathLink from " + source + (cause.empty() ? "" : ": " + cause));
    if (mBridge.onDeathLink) {
        mBridge.onDeathLink(source, cause);
    }
}

} // namespace Archipelia
