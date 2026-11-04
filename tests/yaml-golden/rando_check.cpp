// Standalone check of the Randomizer tab bridge (Options/RandoSettingsMap.cpp). Not part of the game build.
//
//   rando_check <data dir> <rando dir>
//
// <data dir> holds the shipped options.json and options.meta.json; <rando dir> the <name>.json scenarios and their
// <name>.expected.txt files (written by hand from the mapping rules, see the commit message: not yet verified by a
// run). A scenario lists Randomizer settings by enum name; the check reads them through ReadRandoSettings, applies
// the reading to the apworld defaults, writes the player YAML and compares the lines that differ from the default
// YAML (plus the ignored settings) with the expected file. A scenario with "roundTrip" is also planned back
// (PlanRandoWrites): every setting it names must come back with the same value.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <vector>

#include "soh/Network/Archipelia/Options/OptionSchema.h"
#include "soh/Network/Archipelia/Options/OptionValues.h"
#include "soh/Network/Archipelia/Options/PlayerYaml.h"
#include "soh/Network/Archipelia/Options/RandoSettingsMap.h"

namespace fs = std::filesystem;
using namespace Archipelia;

namespace {

struct Report {
    int failures = 0;

    void Expect(bool condition, const std::string& what) {
        if (!condition) {
            failures++;
            std::cout << "FAIL: " << what << "\n";
        }
    }
};

// Every RSK_ and RO_ enumerator by name, expanded from the enum lists of the game.
const std::map<std::string, int>& EnumValues() {
    static const std::map<std::string, int> table = {
#define RANDO_ENUM_BEGIN(EnumName)
#define RANDO_ENUM_ITEM(name, ...) { #name, static_cast<int>(name) },
#define RANDO_ENUM_END(EnumName)
#include "soh/Enhancements/randomizer/randomizerEnums/RandomizerSettingKey.h"
#include "soh/Enhancements/randomizer/randomizerEnums/RandomizerOptions.h"
#undef RANDO_ENUM_BEGIN
#undef RANDO_ENUM_ITEM
#undef RANDO_ENUM_END
    };
    return table;
}

const std::map<int, std::string>& SettingNames() {
    static const std::map<int, std::string> names = [] {
        std::map<int, std::string> result;
        for (const auto& [name, value] : EnumValues()) {
            if (name.starts_with("RSK_")) {
                result.emplace(value, name);
            }
        }
        return result;
    }();
    return names;
}

bool ReadFile(const fs::path& path, std::string& text) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    text = buffer.str();
    return true;
}

std::vector<std::string> SplitLines(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(line);
    }
    return lines;
}

// The Randomizer tab of a scenario.
class FixtureSource : public RandoSettingSource {
  public:
    std::map<RandomizerSettingKey, int> values;
    std::set<RandomizerSettingKey> nonDefault;
    std::vector<std::string> tricks;

    std::optional<int> Value(RandomizerSettingKey key) const override {
        const auto it = values.find(key);
        return it == values.end() ? std::nullopt : std::optional<int>(it->second);
    }
    bool IsDefault(RandomizerSettingKey key) const override {
        return !nonDefault.contains(key);
    }
    std::string Name(RandomizerSettingKey) const override {
        return std::string(); // the report then uses the enum name
    }
    std::string EnumName(RandomizerSettingKey key) const override {
        const auto it = SettingNames().find(static_cast<int>(key));
        return it == SettingNames().end() ? std::string() : it->second;
    }
    std::vector<std::string> EnabledTricks() const override {
        return tricks;
    }
};

bool EnumFromJson(const Json& node, int& out, std::string& error) {
    if (node.is_number_integer()) {
        out = node.get<int>();
        return true;
    }
    if (node.is_string()) {
        const auto it = EnumValues().find(node.get<std::string>());
        if (it != EnumValues().end()) {
            out = it->second;
            return true;
        }
    }
    error = "unknown enum value " + node.dump();
    return false;
}

bool LoadSettings(const Json& object, FixtureSource& source, bool nonDefault, std::string& error) {
    if (!object.is_object()) {
        return true;
    }
    for (const auto& [name, node] : object.items()) {
        const auto key = EnumValues().find(name);
        int value = 0;
        if (key == EnumValues().end() || !EnumFromJson(node, value, error)) {
            error = error.empty() ? "unknown setting " + name : error;
            return false;
        }
        const auto setting = static_cast<RandomizerSettingKey>(key->second);
        source.values[setting] = value;
        if (nonDefault) {
            source.nonDefault.insert(setting);
        }
    }
    return true;
}

// Lines of 'actual' that 'base' does not have (as a multiset), in the order of 'actual'.
std::vector<std::string> LinesNotIn(const std::string& base, const std::string& actual) {
    std::multiset<std::string> available;
    for (const std::string& line : SplitLines(base)) {
        available.insert(line);
    }
    std::vector<std::string> extra;
    for (const std::string& line : SplitLines(actual)) {
        const auto it = available.find(line);
        if (it != available.end()) {
            available.erase(it);
        } else {
            extra.push_back(line);
        }
    }
    return extra;
}

void CompareLines(Report& report, const std::string& what, const std::vector<std::string>& expected,
                  const std::vector<std::string>& actual) {
    if (expected == actual) {
        return;
    }
    report.failures++;
    size_t i = 0;
    while (i < expected.size() && i < actual.size() && expected[i] == actual[i]) {
        i++;
    }
    std::cout << "FAIL: " << what << " differs at entry " << (i + 1) << " (expected " << expected.size() << ", got "
              << actual.size() << ")\n  expected: " << (i < expected.size() ? expected[i] : "<end>")
              << "\n  actual:   " << (i < actual.size() ? actual[i] : "<end>") << "\n";
}

void CheckScenario(Report& report, const fs::path& scenarioPath, const OptionSchema& schema) {
    const std::string name = scenarioPath.stem().string();
    std::string text;
    report.Expect(ReadFile(scenarioPath, text), name + ": cannot read the scenario");
    const Json scenario = Json::parse(text, nullptr, false);
    if (!scenario.is_object()) {
        report.Expect(false, name + ": the scenario is not a JSON object");
        return;
    }
    FixtureSource source;
    std::string error;
    report.Expect(LoadSettings(scenario.value("settings", Json::object()), source, true, error), name + ": " + error);
    report.Expect(LoadSettings(scenario.value("atDefault", Json::object()), source, false, error), name + ": " + error);
    for (const Json& trick : scenario.value("tricks", Json::array())) {
        source.tricks.push_back(trick.get<std::string>());
    }

    const RandoReading reading = ReadRandoSettings(source, schema);
    OptionValues defaults(schema);
    OptionValues values(schema);
    ApplyReading(reading, values);
    const PlayerYamlResult base = RenderPlayerYaml("Rando", schema.Game(), defaults, schema);
    const PlayerYamlResult rendered = RenderPlayerYaml("Rando", schema.Game(), values, schema);
    report.Expect(base.ok && rendered.ok, name + ": render failed: " + base.ErrorText() + rendered.ErrorText());

    // Expected: the YAML lines that differ from the defaults, then "# ignored" and the names.
    std::string expectedText;
    report.Expect(ReadFile(scenarioPath.parent_path() / (name + ".expected.txt"), expectedText),
                  name + ": missing " + name + ".expected.txt");
    std::vector<std::string> expectedYaml;
    std::vector<std::string> expectedIgnored;
    bool inIgnored = false;
    for (const std::string& line : SplitLines(expectedText)) {
        if (line == "# ignored") {
            inIgnored = true;
        } else if (!line.empty()) {
            (inIgnored ? expectedIgnored : expectedYaml).push_back(line);
        }
    }
    CompareLines(report, name + " YAML lines", expectedYaml, LinesNotIn(base.text, rendered.text));
    CompareLines(report, name + " ignored settings", expectedIgnored, reading.ignored);

    // The written YAML reads back to the same values.
    const ParsedPlayerYaml parsed = ParsePlayerYaml(rendered.text, schema);
    report.Expect(parsed.ok, name + ": import failed: " + parsed.error);
    report.Expect(parsed.values.ToJson() == values.ToJson(), name + ": the YAML does not read back to the same values");

    if (!scenario.value("roundTrip", false)) {
        return;
    }
    // Back to the Randomizer tab: every setting of the scenario must be written with its value.
    const RandoWritePlan plan = PlanRandoWrites(values, schema);
    std::map<RandomizerSettingKey, int> written;
    for (const RandoWrite& write : plan.writes) {
        written[write.key] = write.index; // a later write wins, like the CVars
    }
    for (const auto& [key, value] : source.values) {
        const auto it = written.find(key);
        const std::string setting = SettingNames().count(key) != 0 ? SettingNames().at(key) : std::to_string(static_cast<int>(key));
        report.Expect(it != written.end(), name + ": " + setting + " is not written back");
        if (it != written.end()) {
            report.Expect(it->second == value, name + ": " + setting + " comes back as " + std::to_string(it->second) +
                                                  ", not " + std::to_string(value));
        }
    }
    std::vector<std::string> wantTricks = source.tricks;
    std::vector<std::string> gotTricks = plan.enabledTricks;
    std::sort(wantTricks.begin(), wantTricks.end());
    std::sort(gotTricks.begin(), gotTricks.end());
    report.Expect(plan.setsTricks && wantTricks == gotTricks, name + ": the tricks do not come back");
}

// The rows nothing in the Randomizer tab feeds, in schema order.
void CheckArchipelagoOnly(Report& report, const OptionSchema& schema) {
    const std::vector<std::string> expected = {
        "kakariko_gate",
        "enable_all_tricks",
        "shuffle_shops_minimum_price",
        "shuffle_shops_maximum_price",
        "shop_affordable_prices",
        "shuffle_scrubs_minimum_price",
        "shuffle_scrubs_maximum_price",
        "scrub_affordable_prices",
        "shuffle_merchants_minimum_price",
        "shuffle_merchants_maximum_price",
        "merchant_affordable_prices",
        "complete_mask_quest",
        "item_pool",
        "ice_trap_count",
        "ice_trap_filler_replacement",
    };
    CompareLines(report, "Archipelago-only rows", expected, ArchipelagoOnlyKeys(schema));
    report.Expect(IsRandoFedKey("true_no_logic") && IsRandoFedKey("tricks_in_logic") && !IsRandoFedKey("item_pool"),
                  "IsRandoFedKey");
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cout << "usage: rando_check <data dir> <rando dir>\n";
        return 2;
    }
    const fs::path dataDir = argv[1];
    OptionSchema schema;
    std::string error;
    if (!schema.LoadFiles((dataDir / "options.json").string(), (dataDir / "options.meta.json").string(), error)) {
        std::cout << "cannot load the schema: " << error << "\n";
        return 2;
    }
    Report report;
    std::vector<fs::path> scenarios;
    std::error_code code;
    for (const auto& entry : fs::directory_iterator(argv[2], code)) {
        if (entry.path().extension() == ".json") {
            scenarios.push_back(entry.path());
        }
    }
    std::sort(scenarios.begin(), scenarios.end());
    report.Expect(!scenarios.empty(), "no scenarios found in " + std::string(argv[2]));
    for (const fs::path& scenario : scenarios) {
        CheckScenario(report, scenario, schema);
    }
    CheckArchipelagoOnly(report, schema);
    std::cout << (report.failures == 0 ? "OK" : "FAILED") << ": " << scenarios.size() << " scenarios, " << report.failures
              << " failure(s)\n";
    return report.failures == 0 ? 0 : 1;
}
