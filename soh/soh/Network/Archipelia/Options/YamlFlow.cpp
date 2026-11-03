#include "soh/Network/Archipelia/Options/YamlFlow.h"

#include "soh/Network/Archipelia/Options/YamlScalar.h"

namespace Archipelia {

namespace {

const int kMaxFlowDepth = 64;

// A one line flow collection: [a, b], {k: v}, nested, with quoted or plain scalars.
class FlowReader {
  public:
    explicit FlowReader(const std::string& text) : s_(text) {}

    bool Parse(Json& out, std::string& error) {
        const bool ok = Node(out, 0) && Finish();
        error = error_;
        return ok;
    }

  private:
    const std::string& s_;
    size_t pos_ = 0;
    std::string error_;

    bool Fail(const std::string& message) {
        if (error_.empty()) {
            error_ = message;
        }
        return false;
    }
    void Skip() {
        while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t')) {
            pos_++;
        }
    }
    bool At(char c) const {
        return pos_ < s_.size() && s_[pos_] == c;
    }
    bool Finish() {
        Skip();
        return pos_ == s_.size() || Fail("unexpected text after the flow collection");
    }
    bool Quoted(std::string& out) {
        std::string error;
        if (!ParseQuotedScalar(s_, pos_, pos_, out, error)) {
            return Fail(error);
        }
        return true;
    }
    // Plain text up to , ] } or a ':' that ends a key; the raw trimmed text.
    bool Plain(std::string& out) {
        const size_t start = pos_;
        while (pos_ < s_.size()) {
            const char c = s_[pos_];
            const bool keyColon = c == ':' && (pos_ + 1 == s_.size() || std::string(" ,]}").find(s_[pos_ + 1]) != std::string::npos);
            if (c == ',' || c == ']' || c == '}' || keyColon) {
                break;
            }
            pos_++;
        }
        out = TrimYaml(s_.substr(start, pos_ - start));
        if (!out.empty() && StartsYamlReserved(out)) {
            return Fail(YamlReservedMessage(out));
        }
        return true;
    }
    bool Node(Json& out, int depth) {
        Skip();
        if (depth > kMaxFlowDepth) {
            return Fail("flow collections nested too deep");
        }
        if (At('[')) {
            return Sequence(out, depth);
        }
        if (At('{')) {
            return Mapping(out, depth);
        }
        std::string text;
        if (At('"') || At('\'')) {
            if (!Quoted(text)) {
                return false;
            }
            out = text;
            return true;
        }
        if (!Plain(text)) {
            return false;
        }
        out = ResolveYamlScalar(text);
        return true;
    }
    bool Sequence(Json& out, int depth) {
        out = Json::array();
        pos_++;
        for (;;) {
            Skip();
            if (At(']')) {
                pos_++;
                return true;
            }
            Json item;
            if (!Node(item, depth + 1)) {
                return false;
            }
            out.push_back(std::move(item));
            Skip();
            if (At(',')) {
                pos_++;
            } else if (!At(']')) {
                return Fail("expected ',' or ']' in a flow list");
            }
        }
    }
    bool Mapping(Json& out, int depth) {
        out = Json::object();
        pos_++;
        for (;;) {
            Skip();
            if (At('}')) {
                pos_++;
                return true;
            }
            std::string key;
            const bool quoted = At('"') || At('\'');
            if (!(quoted ? Quoted(key) : Plain(key))) {
                return false;
            }
            Skip();
            Json value;
            if (At(':')) {
                pos_++;
                Skip();
                if (!At(',') && !At('}') && !Node(value, depth + 1)) {
                    return false;
                }
            }
            if (out.contains(key)) {
                return Fail("the key \"" + key + "\" is given twice");
            }
            out[key] = std::move(value);
            Skip();
            if (At(',')) {
                pos_++;
            } else if (!At('}')) {
                return Fail("expected ',' or '}' in a flow mapping");
            }
        }
    }
};

} // namespace

bool ParseYamlFlow(const std::string& text, Json& out, std::string& error) {
    return FlowReader(text).Parse(out, error);
}

} // namespace Archipelia
