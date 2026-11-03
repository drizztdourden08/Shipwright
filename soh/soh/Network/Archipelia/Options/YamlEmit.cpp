#include "soh/Network/Archipelia/Options/YamlEmit.h"

#include <vector>

namespace Archipelia {

namespace {

const size_t kMaxDepth = 64;

// /^(?:true|false|yes|no|on|off|y|n|null|random)$/i
bool IsReserved(const std::string& text) {
    static const char* const words[] = { "true", "false", "yes", "no", "on", "off", "y", "n", "null", "random" };
    std::string lower;
    for (const char c : text) {
        lower += c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
    }
    for (const char* word : words) {
        if (lower == word) {
            return true;
        }
    }
    return false;
}

// /^[A-Za-z_][\w ./()-]*$/ : ASCII only, no newline.
bool IsPlain(const std::string& text) {
    const char first = text.empty() ? ' ' : text[0];
    if (!((first >= 'A' && first <= 'Z') || (first >= 'a' && first <= 'z') || first == '_')) {
        return false;
    }
    for (const char c : text) {
        const bool allowed = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                             c == '_' || c == ' ' || c == '.' || c == '/' || c == '(' || c == ')' || c == '-';
        if (!allowed) {
            return false;
        }
    }
    return true;
}

// /[\p{Cc}\u2028\u2029\ufeff\ufffe\uffff"\\]/u
bool NeedsEscape(char32_t c) {
    return c <= 0x1F || (c >= 0x7F && c <= 0x9F) || c == 0x2028 || c == 0x2029 || c == 0xFEFF || c == 0xFFFE ||
           c == 0xFFFF || c == '"' || c == '\\';
}

void AppendEscaped(char32_t c, std::string& out) {
    switch (c) {
        case '"':
            out += "\\\"";
            return;
        case '\\':
            out += "\\\\";
            return;
        case '\n':
            out += "\\n";
            return;
        case '\r':
            out += "\\r";
            return;
        case '\t':
            out += "\\t";
            return;
    }
    static const char digits[] = "0123456789abcdef";
    out += "\\u";
    for (int shift = 12; shift >= 0; shift -= 4) {
        out += digits[(c >> shift) & 0xF];
    }
}

bool FormatScalar(const Json& value, std::string& out, std::string& error) {
    if (value.is_null()) {
        out = "null";
        return true;
    }
    if (value.is_boolean()) {
        out = value.get<bool>() ? "true" : "false";
        return true;
    }
    if (value.is_number()) {
        if (!FormatJsonNumber(value, out)) {
            error = "The number " + out + " cannot be written as plain YAML.";
            return false;
        }
        return true;
    }
    if (value.is_string()) {
        return FormatYamlString(value.get<std::string>(), out, error);
    }
    error = "A value of this type cannot be written as YAML.";
    return false;
}

bool IsBlock(const Json& value) {
    return (value.is_array() || value.is_object()) && !value.empty();
}

// "[]" or "{}" for an empty container, else a scalar.
bool FormatInline(const Json& value, std::string& out, std::string& error) {
    if (value.is_array() && value.empty()) {
        out = "[]";
        return true;
    }
    if (value.is_object() && value.empty()) {
        out = "{}";
        return true;
    }
    return FormatScalar(value, out, error);
}

bool EmitLines(const Json& value, size_t depth, std::vector<std::string>& lines, std::string& error);

bool EmitItem(const Json& item, size_t depth, std::vector<std::string>& lines, std::string& error) {
    const std::string pad(depth * 2, ' ');
    if (!IsBlock(item)) {
        std::string text;
        if (!FormatInline(item, text, error)) {
            return false;
        }
        lines.push_back(pad + "- " + text);
        return true;
    }
    std::vector<std::string> child;
    if (!EmitLines(item, depth + 1, child, error)) {
        return false;
    }
    // The first line of the item sits on the dash line: drop its indent.
    const size_t firstText = child[0].find_first_not_of(' ');
    lines.push_back(pad + "- " + child[0].substr(firstText));
    lines.insert(lines.end(), child.begin() + 1, child.end());
    return true;
}

bool EmitLines(const Json& value, size_t depth, std::vector<std::string>& lines, std::string& error) {
    if (depth > kMaxDepth) {
        error = "A value is nested deeper than " + std::to_string(kMaxDepth) + " levels.";
        return false;
    }
    const std::string pad(depth * 2, ' ');
    if (value.is_array()) {
        for (const Json& item : value) {
            if (!EmitItem(item, depth, lines, error)) {
                return false;
            }
        }
        return true;
    }
    if (value.is_object()) {
        for (const auto& [key, child] : value.items()) {
            std::string name;
            if (!FormatYamlString(key, name, error)) {
                return false;
            }
            if (IsBlock(child)) {
                lines.push_back(pad + name + ":");
                if (!EmitLines(child, depth + 1, lines, error)) {
                    return false;
                }
                continue;
            }
            std::string text;
            if (!FormatInline(child, text, error)) {
                return false;
            }
            lines.push_back(pad + name + ": " + text);
        }
        return true;
    }
    std::string text;
    if (!FormatScalar(value, text, error)) {
        return false;
    }
    lines.push_back(pad + text);
    return true;
}

} // namespace

bool FormatYamlString(const std::string& text, std::string& out, std::string& error) {
    std::vector<char32_t> points;
    if (!DecodeUtf8(text, points)) {
        error = "A text holds half of a Unicode pair and cannot be written.";
        return false;
    }
    const bool trailingSpace = !text.empty() && text.back() == ' ';
    if (!trailingSpace && !IsReserved(text) && IsPlain(text)) {
        out = text;
        return true;
    }
    out = "\"";
    for (const char32_t c : points) {
        if (NeedsEscape(c)) {
            AppendEscaped(c, out);
        } else {
            AppendUtf8(c, out);
        }
    }
    out += "\"";
    return true;
}

bool EmitYaml(const Json& value, std::string& out, std::string& error) {
    std::vector<std::string> lines;
    if (!EmitLines(value, 0, lines, error)) {
        return false;
    }
    out.clear();
    for (const std::string& line : lines) {
        out += line;
        out += '\n';
    }
    if (lines.empty()) {
        out = "\n";
    }
    return true;
}

} // namespace Archipelia
