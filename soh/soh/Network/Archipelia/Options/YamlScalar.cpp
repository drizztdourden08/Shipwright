#include "soh/Network/Archipelia/Options/YamlScalar.h"

#include <cmath>
#include <cstdlib>

namespace Archipelia {

namespace {

bool IsDigit(char c) {
    return c >= '0' && c <= '9';
}

bool AllOf(const std::string& text, size_t from, bool (*test)(char)) {
    if (from >= text.size()) {
        return false;
    }
    for (size_t i = from; i < text.size(); i++) {
        if (!test(text[i])) {
            return false;
        }
    }
    return true;
}

bool IsOctalDigit(char c) {
    return c >= '0' && c <= '7';
}

bool IsHexDigit(char c) {
    return IsDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool OneOf(const std::string& text, std::initializer_list<const char*> words) {
    for (const char* word : words) {
        if (text == word) {
            return true;
        }
    }
    return false;
}

// [-+]?(digits)?.(digits)?([eE][-+]?digits)?  with a dot and at least one digit before the exponent
bool IsFloat(const std::string& text) {
    size_t i = text[0] == '-' || text[0] == '+' ? 1 : 0;
    size_t digits = 0;
    while (i < text.size() && IsDigit(text[i])) {
        i++, digits++;
    }
    if (i >= text.size() || text[i] != '.') {
        return false;
    }
    i++;
    while (i < text.size() && IsDigit(text[i])) {
        i++, digits++;
    }
    if (digits == 0) {
        return false;
    }
    if (i < text.size() && (text[i] == 'e' || text[i] == 'E')) {
        i++;
        if (i < text.size() && (text[i] == '-' || text[i] == '+')) {
            i++;
        }
        if (i >= text.size() || !AllOf(text, i, IsDigit)) {
            return false;
        }
        return true;
    }
    return i == text.size();
}

bool ReadHex(const std::string& text, size_t at, size_t count, char32_t& value) {
    if (at + count > text.size()) {
        return false;
    }
    value = 0;
    for (size_t i = at; i < at + count; i++) {
        if (!IsHexDigit(text[i])) {
            return false;
        }
        const char c = text[i];
        value = value * 16 + static_cast<char32_t>(IsDigit(c) ? c - '0' : (c | 0x20) - 'a' + 10);
    }
    return true;
}

struct SimpleEscape {
    char letter;
    char32_t value;
};

const SimpleEscape kSimpleEscapes[] = {
    { '0', 0 },   { 'a', 7 },     { 'b', 8 },      { 't', 9 },      { '\t', 9 },      { 'n', 10 },
    { 'v', 11 },  { 'f', 12 },    { 'r', 13 },     { 'e', 27 },     { ' ', ' ' },     { '"', '"' },
    { '/', '/' }, { '\\', '\\' }, { 'N', 0x85 },   { '_', 0xA0 },   { 'L', 0x2028 },   { 'P', 0x2029 },
};

// \xHH, \uHHHH and \UHHHHHHHH ; a high surrogate must be followed by a \u low surrogate.
bool ParseHexEscape(const std::string& text, size_t i, char32_t& value, size_t& length, std::string& error) {
    const char c = text[i + 1];
    const size_t count = c == 'x' ? 2 : (c == 'u' ? 4 : 8);
    if (!ReadHex(text, i + 2, count, value)) {
        error = std::string("bad \\") + c + " escape in a quoted text";
        return false;
    }
    length = 2 + count;
    if (value >= 0xD800 && value <= 0xDBFF) {
        char32_t low = 0;
        if (text.compare(i + length, 2, "\\u") != 0 || !ReadHex(text, i + length + 2, 4, low) || low < 0xDC00 ||
            low > 0xDFFF) {
            error = "a lone surrogate escape in a quoted text";
            return false;
        }
        value = 0x10000 + ((value - 0xD800) << 10) + (low - 0xDC00);
        length += 6;
    } else if ((value >= 0xDC00 && value <= 0xDFFF) || value > 0x10FFFF) {
        error = "an escape that is not a Unicode character in a quoted text";
        return false;
    }
    return true;
}

bool ParseEscape(const std::string& text, size_t& i, std::string& out, std::string& error) {
    const char c = text[i + 1];
    char32_t value = 0;
    size_t length = 2;
    bool known = false;
    for (const SimpleEscape& escape : kSimpleEscapes) {
        if (escape.letter == c) {
            value = escape.value;
            known = true;
        }
    }
    if (!known && (c == 'x' || c == 'u' || c == 'U')) {
        if (!ParseHexEscape(text, i, value, length, error)) {
            return false;
        }
        known = true;
    }
    if (!known) {
        error = std::string("unknown escape \\") + c + " in a quoted text";
        return false;
    }
    AppendUtf8(value, out);
    i += length;
    return true;
}

} // namespace

Json ResolveYamlScalar(const std::string& text) {
    if (text.empty() || text == "~" || OneOf(text, { "null", "Null", "NULL" })) {
        return nullptr;
    }
    if (OneOf(text, { "true", "True", "TRUE", "yes", "Yes", "YES", "on", "On", "ON" })) {
        return true;
    }
    if (OneOf(text, { "false", "False", "FALSE", "no", "No", "NO", "off", "Off", "OFF" })) {
        return false;
    }
    const bool signedNumber = text[0] == '-' || text[0] == '+';
    const std::string digits = signedNumber ? text.substr(1) : text;
    if (!digits.empty() && AllOf(digits, 0, IsDigit)) {
        const bool leadingZero = digits.size() > 1 && digits[0] == '0';
        if (leadingZero && !AllOf(digits, 1, IsOctalDigit)) {
            return text;
        }
        const double magnitude = std::strtod(digits.c_str(), nullptr);
        if (magnitude >= 9.2e18) {
            return std::strtod(text.c_str(), nullptr);
        }
        const long long value = std::strtoll(digits.c_str(), nullptr, leadingZero ? 8 : 10);
        return static_cast<int64_t>(text[0] == '-' ? -value : value);
    }
    if (digits.size() > 2 && digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X') && AllOf(digits, 2, IsHexDigit) &&
        digits.size() <= 17) {
        const long long value = static_cast<long long>(std::strtoull(digits.c_str() + 2, nullptr, 16));
        return static_cast<int64_t>(text[0] == '-' ? -value : value);
    }
    if (IsFloat(text)) {
        return std::strtod(text.c_str(), nullptr);
    }
    return text;
}

size_t EndOfQuoted(const std::string& text, size_t start) {
    const char quote = text[start];
    for (size_t i = start + 1; i < text.size(); i++) {
        if (quote == '"' && text[i] == '\\') {
            i++;
        } else if (text[i] == quote) {
            if (quote == '\'' && i + 1 < text.size() && text[i + 1] == '\'') {
                i++;
            } else {
                return i + 1;
            }
        }
    }
    return std::string::npos;
}

bool ParseQuotedScalar(const std::string& text, size_t start, size_t& end, std::string& out, std::string& error) {
    end = EndOfQuoted(text, start);
    if (end == std::string::npos) {
        error = "a quoted text that does not close on its line (multi line texts are not supported)";
        return false;
    }
    const char quote = text[start];
    out.clear();
    size_t i = start + 1;
    while (i < end - 1) {
        if (quote == '\'') {
            out += text[i];
            i += text[i] == '\'' ? 2 : 1;
        } else if (text[i] == '\\') {
            if (!ParseEscape(text, i, out, error)) {
                return false;
            }
        } else {
            out += text[i++];
        }
    }
    return true;
}

std::string TrimYaml(const std::string& text) {
    const size_t begin = text.find_first_not_of(" \t");
    if (begin == std::string::npos) {
        return "";
    }
    return text.substr(begin, text.find_last_not_of(" \t") - begin + 1);
}

bool StartsYamlReserved(const std::string& text) {
    return text.find_first_of("&*!|>") == 0;
}

std::string YamlReservedMessage(const std::string& text) {
    if (text[0] == '|' || text[0] == '>') {
        return "block scalars (| and >) are not supported";
    }
    return "anchors, aliases and tags are not supported";
}


} // namespace Archipelia
