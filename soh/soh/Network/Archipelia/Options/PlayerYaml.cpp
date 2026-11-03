#include "soh/Network/Archipelia/Options/PlayerYaml.h"

#include "soh/Network/Archipelia/Options/OptionCheck.h"
#include "soh/Network/Archipelia/Options/YamlEmit.h"

namespace Archipelia {

namespace {

const size_t kMaxSlotNameLength = 16;
const char* const kTopLevelKeys[] = { "name", "game", "description", "requires", "triggers" };

void CheckSlotName(const std::string& slot, std::vector<std::string>& issues) {
    std::vector<char32_t> points;
    if (slot.empty()) {
        issues.push_back("slotName must be a non-empty text.");
    } else if (!DecodeUtf8(slot, points)) {
        issues.push_back("slotName is not valid UTF-8 text.");
    } else if (IsJsWhitespace(points.front()) || IsJsWhitespace(points.back())) {
        issues.push_back("slotName must not start or end with a space.");
    } else if (points.size() > kMaxSlotNameLength) {
        issues.push_back("slotName \"" + slot + "\" is longer than " + std::to_string(kMaxSlotNameLength) +
                         " characters, which Archipelago cuts.");
    } else {
        for (const char32_t c : points) {
            if (c <= 0x1F || (c >= 0x7F && c <= 0x9F) || c == '{' || c == '}') {
                issues.push_back("slotName must not hold control characters, \"{\" or \"}\".");
                return;
            }
        }
    }
}

void CheckGame(const std::string& game, std::vector<std::string>& issues) {
    std::vector<char32_t> points;
    bool blank = true;
    if (DecodeUtf8(game, points)) {
        for (const char32_t c : points) {
            blank = blank && IsJsWhitespace(c);
        }
    } else {
        blank = false;
    }
    if (blank) {
        issues.push_back("game must be a non-empty text.");
        return;
    }
    for (const char* key : kTopLevelKeys) {
        if (game == key) {
            issues.push_back("game \"" + game + "\" collides with a key of the player file.");
        }
    }
}

} // namespace

std::string PlayerYamlResult::ErrorText() const {
    std::string text = "The player YAML input is not valid:";
    for (const std::string& issue : issues) {
        text += "\n- " + issue;
    }
    return text;
}

PlayerYamlResult RenderPlayerYaml(const std::string& slot, const std::string& game, const OptionValues& values,
                                  const OptionSchema& schema, const std::optional<std::string>& description) {
    PlayerYamlResult result;
    CheckSlotName(slot, result.issues);
    CheckGame(game, result.issues);

    Json block = Json::object();
    for (const OptionDef& def : schema.Options()) {
        const Json* stored = values.Get(def.key);
        if (stored == nullptr) {
            continue;
        }
        Json checked;
        Json yamlValue;
        std::string error;
        if (CheckOptionValue(def, *stored, checked, error) && ToYamlValue(def, checked, yamlValue, error)) {
            block[def.key] = std::move(yamlValue);
        } else {
            result.issues.push_back(error);
        }
    }

    if (result.issues.empty()) {
        Json document = Json::object();
        document["name"] = slot;
        if (description.has_value()) {
            document["description"] = *description;
        }
        document["game"] = game;
        document[game] = std::move(block);
        std::string error;
        if (!EmitYaml(document, result.text, error)) {
            result.issues.push_back(error);
        }
    }
    result.ok = result.issues.empty();
    if (!result.ok) {
        result.text.clear();
    }
    return result;
}

} // namespace Archipelia
