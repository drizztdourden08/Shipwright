#include "soh/Network/Archipelia/Options/OptionCheck.h"

#include <algorithm>
#include <cmath>

namespace Archipelia {

namespace {

bool IsRollWord(const std::string& text) {
    if (text.size() != 6) {
        return false;
    }
    const char* word = "random";
    for (size_t i = 0; i < 6; i++) {
        const char c = text[i] >= 'A' && text[i] <= 'Z' ? static_cast<char>(text[i] + 32) : text[i];
        if (c != word[i]) {
            return false;
        }
    }
    return true;
}

bool IsRoll(const Json& value) {
    return value.is_string() && IsRollWord(value.get<std::string>());
}

// The choice whose value is a roll word, if the row has one (the kit's "own" random).
const OptionChoice* OwnRandom(const OptionDef& def) {
    for (const OptionChoice& choice : def.choices) {
        if (IsRollWord(choice.value)) {
            return &choice;
        }
    }
    return nullptr;
}

bool Fail(const OptionDef& def, const std::string& message, std::string& error) {
    error = def.key + ": " + message;
    return false;
}

bool CheckChoice(const OptionDef& def, const Json& value, Json& stored, std::string& error) {
    std::string text;
    bool spelled = true;
    if (value.is_string()) {
        text = value.get<std::string>();
    } else if (value.is_number()) {
        FormatJsonNumber(value, text);
    } else if (value.is_boolean()) {
        text = value.get<bool>() ? "true" : "false";
    } else {
        spelled = false;
    }
    if (spelled) {
        for (const OptionChoice& choice : def.choices) {
            if (choice.value == text) {
                stored = choice.value;
                return true;
            }
        }
    }
    std::string allowed;
    for (const OptionChoice& choice : def.choices) {
        allowed += (allowed.empty() ? "" : ", ") + choice.value;
    }
    return Fail(def, DescribeValue(value) + " is not one of: " + allowed + ".", error);
}

bool CheckRange(const OptionDef& def, const Json& value, Json& stored, std::string& error) {
    int64_t number = 0;
    if (!value.is_number() || !JsonIntegral(value, number)) {
        return Fail(def, "expected a whole number, got " + DescribeValue(value) + ".", error);
    }
    if (static_cast<double>(number) < def.rangeMin || static_cast<double>(number) > def.rangeMax) {
        std::string low;
        std::string high;
        FormatJsNumber(def.rangeMin, low);
        FormatJsNumber(def.rangeMax, high);
        return Fail(def, std::to_string(number) + " is outside " + low + " to " + high + ".", error);
    }
    stored = number;
    return true;
}

// A set or list: an array of names listed in def.names. A set refuses a name given twice. Stored as given.
bool CheckNameList(const OptionDef& def, const Json& value, Json& stored, std::string& error) {
    if (!value.is_array()) {
        return Fail(def, "expected a list of names, got " + DescribeValue(value) + ".", error);
    }
    for (const Json& name : value) {
        const bool listed = name.is_string() &&
                            std::find(def.names.begin(), def.names.end(), name.get<std::string>()) != def.names.end();
        if (!listed) {
            std::string allowed;
            for (const std::string& entry : def.names) {
                allowed += (allowed.empty() ? "" : ", ") + entry;
            }
            return Fail(def, DescribeValue(name) + " is not one of: " + allowed + ".", error);
        }
    }
    if (def.kind == OptionKind::Set) {
        for (size_t i = 0; i < value.size(); i++) {
            for (size_t j = 0; j < i; j++) {
                if (value[j] == value[i]) {
                    return Fail(def, DescribeValue(value[i]) + " is listed twice in a set.", error);
                }
            }
        }
    }
    stored = value;
    return true;
}

} // namespace

bool CheckOptionValue(const OptionDef& def, const Json& value, Json& stored, std::string& error) {
    if (IsRoll(value)) {
        const OptionChoice* own = def.kind == OptionKind::Choice ? OwnRandom(def) : nullptr;
        if (own != nullptr) {
            stored = own->value;
            return true;
        }
        if (def.kind != OptionKind::Text && def.kind != OptionKind::Dict && def.kind != OptionKind::Set &&
            def.kind != OptionKind::List) {
            return Fail(def,
                        "\"random\" is a roll for Archipelago to decide, which a player file from a client does not "
                        "use. Give a fixed value.",
                        error);
        }
    }
    switch (def.kind) {
        case OptionKind::Toggle:
            if (!value.is_boolean()) {
                return Fail(def, "expected true or false, got " + DescribeValue(value) + ".", error);
            }
            stored = value;
            return true;
        case OptionKind::Choice:
            return CheckChoice(def, value, stored, error);
        case OptionKind::Range:
            return CheckRange(def, value, stored, error);
        case OptionKind::Text:
            if (!value.is_string()) {
                return Fail(def, "expected a text, got " + DescribeValue(value) + ".", error);
            }
            stored = value;
            return true;
        case OptionKind::Dict:
            if (!value.is_object()) {
                return Fail(def, "expected an object, got " + DescribeValue(value) + ".", error);
            }
            stored = value;
            return true;
        case OptionKind::Set:
        case OptionKind::List:
            return CheckNameList(def, value, stored, error);
    }
    return Fail(def, "unknown option kind.", error);
}

bool ToYamlValue(const OptionDef& def, const Json& stored, Json& out, std::string& error) {
    if (def.kind != OptionKind::Choice) {
        out = stored;
        return true;
    }
    const std::string text = stored.is_string() ? stored.get<std::string>() : std::string();
    if (IsRollWord(text)) {
        const OptionChoice* own = OwnRandom(def);
        if (own != nullptr) {
            out = own->id;
            return true;
        }
    }
    if (!def.numeric) {
        out = text;
        return true;
    }
    double number = 0;
    if (!ParseJsNumber(text, number)) {
        error = "The number NaN cannot be written as plain YAML.";
        return false;
    }
    int64_t whole = 0;
    if (std::floor(number) == number && JsonIntegral(Json(number), whole)) {
        out = whole;
    } else {
        out = number;
    }
    return true;
}

} // namespace Archipelia
