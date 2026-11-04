#include "LobbyBeacon.h"

#include <algorithm>
#include <cctype>

#include <nlohmann/json.hpp>

#include "LobbyMessages.h"

namespace Archipelia::Lobby {

namespace {

using json = nlohmann::json;

// text64: 1 to 64 characters, none of the control characters. The limit counts characters, not bytes.
bool IsText64(const json& value) {
    if (!value.is_string()) {
        return false;
    }
    const std::string& text = value.get_ref<const std::string&>();
    size_t characters = 0;
    for (const unsigned char c : text) {
        if (c < 0x20 || c == 0x7f) {
            return false;
        }
        if ((c & 0xC0) != 0x80) {
            ++characters;
        }
    }
    return characters >= 1 && characters <= 64;
}

bool IsId(const json& value) {
    if (!value.is_string()) {
        return false;
    }
    const std::string& text = value.get_ref<const std::string&>();
    return text.size() >= 4 && text.size() <= 64 && std::all_of(text.begin(), text.end(), [](unsigned char c) {
               return std::isalnum(c) != 0 || c == '_' || c == '-';
           });
}

// X.Y.Z, digits only.
bool IsApVersion(const json& value) {
    if (!value.is_string() || value.get_ref<const std::string&>().size() > 32) {
        return false;
    }
    int dots = 0;
    size_t digits = 0;
    for (const unsigned char c : value.get_ref<const std::string&>()) {
        if (c == '.') {
            if (digits == 0) {
                return false;
            }
            ++dots;
            digits = 0;
        } else if (std::isdigit(c) != 0) {
            ++digits;
        } else {
            return false;
        }
    }
    return dots == 2 && digits > 0;
}

bool IsIntIn(const json& value, int64_t low, int64_t high) {
    return value.is_number_integer() && value.get<int64_t>() >= low && value.get<int64_t>() <= high;
}

} // namespace

std::optional<Beacon> ParseBeacon(const std::string& datagram) {
    if (datagram.size() > static_cast<size_t>(kBeaconMaxBytes)) {
        return std::nullopt;
    }
    const json value = json::parse(datagram, nullptr, false);
    if (!value.is_object() || value.value("app", std::string()) != "archipelia") {
        return std::nullopt;
    }
    if (!value.contains("name") || !IsText64(value.at("name")) || !value.contains("id") || !IsId(value.at("id")) ||
        !value.contains("protocol") || !IsIntIn(value.at("protocol"), 1, 1000000) || !value.contains("ap") ||
        !IsApVersion(value.at("ap")) || !value.contains("open") || !value.at("open").is_boolean() ||
        !value.contains("port") || !IsIntIn(value.at("port"), 1, 65535)) {
        return std::nullopt;
    }
    Beacon beacon;
    beacon.name = value.at("name").get<std::string>();
    beacon.id = value.at("id").get<std::string>();
    beacon.protocol = value.at("protocol").get<int>();
    beacon.ap = value.at("ap").get<std::string>();
    beacon.open = value.at("open").get<bool>();
    beacon.port = value.at("port").get<int>();
    return beacon;
}

bool BeaconCompatible(const Beacon& beacon) {
    return beacon.protocol == kProtocolVersion;
}

int HostRank(const std::string& host) {
    if (host == "::1" || host.rfind("127.", 0) == 0) {
        return 0;
    }
    std::string lower = host;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower.rfind("169.254.", 0) == 0 || lower.rfind("fe80:", 0) == 0) {
        return 1;
    }
    return 2;
}

std::string BeaconAddress(const std::string& host, int port) {
    const bool v6 = host.find(':') != std::string::npos;
    return (v6 ? "[" + host + "]" : host) + ":" + std::to_string(port);
}

} // namespace Archipelia::Lobby
