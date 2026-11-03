#include "soh/Network/Archipelia/Options/YamlParse.h"

#include <vector>

#include "soh/Network/Archipelia/Options/YamlFlow.h"
#include "soh/Network/Archipelia/Options/YamlScalar.h"

namespace Archipelia {

namespace {

// Cuts a trailing comment: a '#' at the start or after a space, outside quotes. Quotes only open at the start of
// a token, so an apostrophe inside a plain text is left alone.
std::string StripComment(const std::string& line) {
    char quote = 0;
    for (size_t i = 0; i < line.size(); i++) {
        const char c = line[i];
        const char before = i == 0 ? ' ' : line[i - 1];
        if (quote == 0) {
            if ((c == '"' || c == '\'') && std::string(" \t[{,").find(before) != std::string::npos) {
                quote = c;
            } else if (c == '#' && (before == ' ' || before == '\t')) {
                return line.substr(0, i);
            }
        } else if (c == '\\' && quote == '"') {
            i++;
        } else if (c == quote) {
            if (quote == '\'' && i + 1 < line.size() && line[i + 1] == '\'') {
                i++;
            } else {
                quote = 0;
            }
        }
    }
    return line;
}

bool IsSeqEntry(const std::string& text) {
    return text[0] == '-' && (text.size() == 1 || text[1] == ' ');
}

// The index of the ':' that ends the key of a "key: value" line, or npos when the line is not a mapping entry.
size_t FindKeyColon(const std::string& text) {
    const char first = text[0];
    if (first == '[' || first == '{' || first == '#' || StartsYamlReserved(text)) {
        return std::string::npos;
    }
    size_t from = 0;
    if (first == '"' || first == '\'') {
        const size_t end = EndOfQuoted(text, 0);
        if (end == std::string::npos) {
            return std::string::npos;
        }
        const size_t colon = text.find_first_not_of(' ', end);
        const bool isKey = colon != std::string::npos && text[colon] == ':' &&
                           (colon + 1 == text.size() || text[colon + 1] == ' ');
        return isKey ? colon : std::string::npos;
    }
    while ((from = text.find(':', from)) != std::string::npos) {
        if (from + 1 == text.size() || text[from + 1] == ' ') {
            return from;
        }
        from++;
    }
    return std::string::npos;
}

struct Line {
    size_t indent = 0;
    std::string text;
    size_t number = 0;
};

class Reader {
  public:
    bool Run(const std::string& text, Json& out, std::string& error) {
        const bool ok = Prepare(text) && Document(out);
        error = error_;
        return ok;
    }

  private:
    std::vector<Line> lines_;
    size_t pos_ = 0;
    std::string error_;

    bool Fail(size_t line, const std::string& message) {
        if (error_.empty()) {
            error_ = "line " + std::to_string(line) + ": " + message;
        }
        return false;
    }

    bool Prepare(const std::string& text) {
        std::vector<std::string> rawLines;
        size_t start = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
        for (;;) {
            const size_t end = text.find('\n', start);
            rawLines.push_back(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
            if (end == std::string::npos) {
                break;
            }
            start = end + 1;
        }
        bool sawContent = false;
        for (size_t i = 0; i < rawLines.size(); i++) {
            const size_t number = i + 1;
            std::string body = StripComment(rawLines[i]);
            while (!body.empty() && (body.back() == '\r' || body.back() == ' ' || body.back() == '\t')) {
                body.pop_back();
            }
            const size_t indent = body.find_first_not_of(' ');
            if (indent == std::string::npos) {
                continue;
            }
            if (body[indent] == '\t') {
                return Fail(number, "tabs are not allowed for indentation");
            }
            const std::string content = body.substr(indent);
            if (content == "---" && !sawContent) {
                sawContent = true;
                continue;
            }
            if (content.compare(0, 3, "---") == 0 || content.compare(0, 3, "...") == 0 || content[0] == '%') {
                return Fail(number, "directives, document markers and several documents are not supported");
            }
            sawContent = true;
            lines_.push_back({ indent, content, number });
        }
        return true;
    }

    bool Document(Json& out) {
        if (lines_.empty()) {
            out = nullptr;
            return true;
        }
        if (!Block(out)) {
            return false;
        }
        return pos_ == lines_.size() || Fail(lines_[pos_].number, "unexpected content");
    }

    // Whatever starts at the current line: a sequence, a mapping or one scalar.
    bool Block(Json& out) {
        const Line line = lines_[pos_];
        if (IsSeqEntry(line.text)) {
            return Sequence(line.indent, out);
        }
        if (FindKeyColon(line.text) != std::string::npos) {
            return Mapping(line.indent, out);
        }
        pos_++;
        return Value(line.text, line.number, out);
    }

    // The value under "key:" or "-" with nothing after it: a deeper block, or null.
    bool Child(size_t parentIndent, bool seqAtParentIndent, Json& out) {
        if (pos_ < lines_.size()) {
            const Line& next = lines_[pos_];
            if (next.indent > parentIndent) {
                return Block(out);
            }
            if (seqAtParentIndent && next.indent == parentIndent && IsSeqEntry(next.text)) {
                return Sequence(parentIndent, out);
            }
        }
        out = nullptr;
        return true;
    }

    bool Value(const std::string& text, size_t number, Json& out) {
        if (text[0] == '[' || text[0] == '{') {
            std::string error;
            return ParseYamlFlow(text, out, error) || Fail(number, error);
        }
        if (text[0] == '"' || text[0] == '\'') {
            std::string value;
            size_t end = 0;
            std::string error;
            if (!ParseQuotedScalar(text, 0, end, value, error)) {
                return Fail(number, error);
            }
            if (end != text.size()) {
                return Fail(number, "unexpected text after a quoted text");
            }
            out = value;
            return true;
        }
        if (StartsYamlReserved(text)) {
            return Fail(number, YamlReservedMessage(text));
        }
        if (text.find(": ") != std::string::npos || text.back() == ':') {
            return Fail(number, "a mapping value is not allowed here (quote the text if it holds ': ')");
        }
        out = ResolveYamlScalar(text);
        return true;
    }

    bool Sequence(size_t indent, Json& out) {
        out = Json::array();
        while (pos_ < lines_.size() && lines_[pos_].indent == indent && IsSeqEntry(lines_[pos_].text)) {
            Line& line = lines_[pos_];
            const std::string rest = line.text.size() > 1 ? TrimYaml(line.text.substr(1)) : "";
            Json item;
            if (rest.empty()) {
                pos_++;
                if (!Child(indent, false, item)) {
                    return false;
                }
            } else if (IsSeqEntry(rest) || FindKeyColon(rest) != std::string::npos) {
                // "- key: v" / "- - x": the rest of the line starts a block at its own column.
                line.indent = indent + (line.text.size() - rest.size());
                line.text = rest;
                if (!Block(item)) {
                    return false;
                }
            } else {
                pos_++;
                if (!Value(rest, line.number, item)) {
                    return false;
                }
            }
            out.push_back(std::move(item));
        }
        if (pos_ < lines_.size() && lines_[pos_].indent > indent) {
            return Fail(lines_[pos_].number, "unexpected indentation");
        }
        return true;
    }

    bool Mapping(size_t indent, Json& out) {
        out = Json::object();
        while (pos_ < lines_.size() && lines_[pos_].indent == indent) {
            const Line line = lines_[pos_];
            const size_t colon = IsSeqEntry(line.text) ? std::string::npos : FindKeyColon(line.text);
            if (colon == std::string::npos) {
                return Fail(line.number, "expected 'key: value'");
            }
            std::string key = TrimYaml(line.text.substr(0, colon));
            if (key[0] == '"' || key[0] == '\'') {
                size_t end = 0;
                std::string error;
                std::string unquoted;
                if (!ParseQuotedScalar(key, 0, end, unquoted, error)) {
                    return Fail(line.number, error);
                }
                key = unquoted;
            }
            if (out.contains(key)) {
                return Fail(line.number, "the key \"" + key + "\" is given twice");
            }
            const std::string rest = TrimYaml(line.text.substr(colon + 1));
            pos_++;
            Json value;
            if (!(rest.empty() ? Child(indent, true, value) : Value(rest, line.number, value))) {
                return false;
            }
            out[key] = std::move(value);
        }
        if (pos_ < lines_.size() && lines_[pos_].indent > indent) {
            return Fail(lines_[pos_].number, "unexpected indentation");
        }
        return true;
    }
};

} // namespace

bool ParseYaml(const std::string& text, Json& out, std::string& error) {
    out = nullptr;
    error.clear();
    return Reader().Run(text, out, error);
}

} // namespace Archipelia
