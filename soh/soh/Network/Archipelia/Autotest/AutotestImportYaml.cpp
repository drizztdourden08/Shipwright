// Archipelia autotest: import a player YAML into the Options state (config "importYaml", board I-13 AC3).
//
// The file is what Archipelago's "Generate Template Options" writes for this world (a UTF-8 BOM, comments, weighted
// options `option: {value: weight}`, `random` values). It goes through the same parser the Options page's Import YAML
// button uses (ParsePlayerYaml against the schema that ships with the build), and is applied the same way
// (OptionsState::ImportYamlText replaces the values). Behaviour documented on ParsePlayerYaml (PlayerYaml.h): a weighted
// option takes the value with the highest weight (the first one on a tie); "random" and "random-*" values, options without
// a row, other games' sections and requires/triggers are left out with a warning, which the result lists as `skipped`.
//
// Called by Autotest.cpp Join() before the preset and the config's own option values, so those still win.
#include "Autotest.h"

#include <spdlog/spdlog.h>

#include "soh/Network/Archipelia/Gui/OptionsState.h"
#include "soh/Network/Archipelia/Options/PlayerYaml.h"
#include "soh/Network/Archipelia/Options/YamlParse.h"

namespace Archipelia::Autotest {

namespace {

bool sAsked = false;
bool sOk = false;
size_t sApplied = 0;
std::string sSlot;
std::string sGame;
std::vector<std::string> sSkipped;
std::vector<std::string> sErrors;

// Options the file sets (keys of the game's section) that the import took: a warning for the header keys (anything at the
// top level but name, game, description and the game's section) does not belong to an option, every other warning does,
// and each option gives at most one.
size_t CountApplied(const std::string& text, const ParsedPlayerYaml& parsed) {
    Json doc;
    std::string error;
    if (!ParseYaml(text, doc, error) || !doc.is_object()) {
        return 0;
    }
    size_t topLevelWarnings = 0;
    for (const auto& [key, node] : doc.items()) {
        if (key != "name" && key != "game" && key != "description" && key != parsed.game) {
            topLevelWarnings++;
        }
    }
    const auto section = doc.find(parsed.game);
    if (section == doc.end() || !section->is_object()) {
        return 0;
    }
    const size_t optionWarnings =
        parsed.warnings.size() > topLevelWarnings ? parsed.warnings.size() - topLevelWarnings : 0;
    return section->size() > optionWarnings ? section->size() - optionWarnings : 0;
}

bool Fail(std::string* error, const std::string& message) {
    sOk = false;
    sErrors.push_back(message);
    if (error != nullptr) {
        *error = "importYaml: " + message;
    }
    SPDLOG_ERROR("[Archipelia] autotest: importYaml: {}", message);
    return false;
}

} // namespace

bool RunImportYaml(const Config& config, std::string* error) {
    if (config.importYaml.empty()) {
        return true;
    }
    sAsked = true;
    OptionsState& options = OptionsState::Instance();
    options.EnsureLoaded();
    if (!options.Ready()) {
        return Fail(error, "the option schema did not load: " + options.LoadError());
    }
    std::string text;
    if (!ReadTextFile(config.importYaml, &text)) {
        return Fail(error, "cannot read " + PathText(config.importYaml));
    }
    // The BOM stays in `text` on purpose: handling it is the parser's job (YamlParse.cpp), and that is what is tested.
    const ParsedPlayerYaml parsed = ParsePlayerYaml(text, options.Schema());
    sSkipped = parsed.warnings;
    if (!parsed.ok) {
        return Fail(error, parsed.error);
    }
    sSlot = parsed.slot;
    sGame = parsed.game;
    sApplied = CountApplied(text, parsed);
    std::string message;
    if (!options.ImportYamlText(text, message)) { // the button's call; replaces the values
        return Fail(error, message);
    }
    sOk = true;
    SPDLOG_INFO("[Archipelia] autotest: importYaml: {} options applied, {} skipped, from {}", sApplied, sSkipped.size(),
                PathText(config.importYaml));
    return true;
}

Json ImportYamlResult() {
    Json result = Json::object();
    if (!sAsked) {
        return result;
    }
    result["importYaml"] = { { "ok", sOk },
                             { "applied", sApplied },
                             { "skipped", sSkipped },
                             { "errors", sErrors },
                             { "slot", sSlot },
                             { "game", sGame } };
    return result;
}

} // namespace Archipelia::Autotest
