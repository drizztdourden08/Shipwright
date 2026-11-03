#include "soh/Network/Archipelia/Options/JsCompat.h"

#include <charconv>
#include <cmath>
#include <cstdlib>

namespace Archipelia {

bool DecodeUtf8(const std::string& text, std::vector<char32_t>& out) {
    out.clear();
    size_t i = 0;
    const size_t size = text.size();
    while (i < size) {
        const unsigned char lead = static_cast<unsigned char>(text[i]);
        char32_t codePoint = 0;
        size_t length = 0;
        if (lead < 0x80) {
            codePoint = lead;
            length = 1;
        } else if (lead >= 0xC2 && lead <= 0xDF) {
            codePoint = lead & 0x1F;
            length = 2;
        } else if (lead >= 0xE0 && lead <= 0xEF) {
            codePoint = lead & 0x0F;
            length = 3;
        } else if (lead >= 0xF0 && lead <= 0xF4) {
            codePoint = lead & 0x07;
            length = 4;
        } else {
            return false;
        }
        if (i + length > size) {
            return false;
        }
        for (size_t k = 1; k < length; k++) {
            const unsigned char next = static_cast<unsigned char>(text[i + k]);
            if ((next & 0xC0) != 0x80) {
                return false;
            }
            codePoint = (codePoint << 6) | (next & 0x3F);
        }
        const bool overlong = (length == 3 && codePoint < 0x800) || (length == 4 && codePoint < 0x10000);
        if (overlong || codePoint > 0x10FFFF || (codePoint >= 0xD800 && codePoint <= 0xDFFF)) {
            return false;
        }
        out.push_back(codePoint);
        i += length;
    }
    return true;
}

void AppendUtf8(char32_t codePoint, std::string& out) {
    if (codePoint < 0x80) {
        out += static_cast<char>(codePoint);
    } else if (codePoint < 0x800) {
        out += static_cast<char>(0xC0 | (codePoint >> 6));
        out += static_cast<char>(0x80 | (codePoint & 0x3F));
    } else if (codePoint < 0x10000) {
        out += static_cast<char>(0xE0 | (codePoint >> 12));
        out += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (codePoint & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (codePoint >> 18));
        out += static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (codePoint & 0x3F));
    }
}

bool IsJsWhitespace(char32_t c) {
    if ((c >= 0x09 && c <= 0x0D) || c == 0x20 || c == 0xA0 || c == 0x1680 || c == 0x2028 || c == 0x2029 ||
        c == 0x202F || c == 0x205F || c == 0x3000 || c == 0xFEFF) {
        return true;
    }
    return c >= 0x2000 && c <= 0x200A;
}

bool ParseJsonText(const std::string& text, const char* what, Json& out, std::string& error) {
    out = Json::parse(text, nullptr, false);
    if (out.is_discarded()) {
        error = std::string("The ") + what + " text is not JSON.";
        return false;
    }
    return true;
}

const Json* JsonField(const Json& object, const char* key) {
    if (!object.is_object()) {
        return nullptr;
    }
    const auto it = object.find(std::string(key));
    return it == object.end() ? nullptr : &*it;
}

bool JsonIntegral(const Json& value, int64_t& out) {
    if (value.is_number_unsigned()) {
        const uint64_t unsignedValue = value.get<uint64_t>();
        if (unsignedValue > static_cast<uint64_t>(INT64_MAX)) {
            return false;
        }
        out = static_cast<int64_t>(unsignedValue);
        return true;
    }
    if (value.is_number_integer()) {
        out = value.get<int64_t>();
        return true;
    }
    if (value.is_number_float()) {
        const double d = value.get<double>();
        if (!std::isfinite(d) || std::floor(d) != d || std::fabs(d) >= 9.2e18) {
            return false;
        }
        out = static_cast<int64_t>(d);
        return true;
    }
    return false;
}

bool JsonToDouble(const Json& value, double& out) {
    if (!value.is_number()) {
        return false;
    }
    out = value.get<double>();
    return true;
}

bool FormatJsNumber(double value, std::string& out) {
    char buffer[128];
    if (!std::isfinite(value)) {
        out = std::isnan(value) ? "NaN" : (value < 0 ? "-Infinity" : "Infinity");
        return false;
    }
    if (value == 0) {
        out = "0";
        return true;
    }
    const double magnitude = std::fabs(value);
    const bool exponent = magnitude < 1e-6 || magnitude >= 1e21;
    const auto result = exponent ? std::to_chars(buffer, buffer + sizeof(buffer), value)
                                 : std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::fixed);
    out.assign(buffer, result.ptr);
    return !exponent;
}

bool FormatJsonNumber(const Json& value, std::string& out) {
    if (value.is_number_float()) {
        return FormatJsNumber(value.get<double>(), out);
    }
    out = value.dump();
    return true;
}

bool ParseJsNumber(const std::string& text, double& out) {
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && (text[begin] == ' ' || (text[begin] >= 9 && text[begin] <= 13))) {
        begin++;
    }
    while (end > begin && (text[end - 1] == ' ' || (text[end - 1] >= 9 && text[end - 1] <= 13))) {
        end--;
    }
    const std::string body = text.substr(begin, end - begin);
    if (body.empty()) {
        out = 0;
        return true;
    }
    if (body.size() > 2 && body[0] == '0' && (body[1] == 'x' || body[1] == 'X')) {
        if (body.find_first_not_of("0123456789abcdefABCDEF", 2) != std::string::npos) {
            return false;
        }
        out = static_cast<double>(std::strtoull(body.c_str() + 2, nullptr, 16));
        return true;
    }
    if (body.find_first_not_of("0123456789+-.eE") != std::string::npos) {
        return false;
    }
    char* parsedEnd = nullptr;
    out = std::strtod(body.c_str(), &parsedEnd);
    return parsedEnd == body.c_str() + body.size() && std::isfinite(out);
}

std::string DescribeValue(const Json& value) {
    std::string text;
    if (value.is_string()) {
        text = value.dump(-1, ' ', false, Json::error_handler_t::replace);
    } else if (value.is_number()) {
        FormatJsonNumber(value, text);
    } else if (value.is_boolean() || value.is_null()) {
        text = value.dump();
    } else if (value.is_array()) {
        return "a list";
    } else {
        return "an object";
    }
    std::vector<char32_t> points;
    if (!DecodeUtf8(text, points) || points.size() <= 40) {
        return text;
    }
    std::string shortened;
    for (size_t i = 0; i < 40; i++) {
        AppendUtf8(points[i], shortened);
    }
    return shortened + "...";
}

} // namespace Archipelia
