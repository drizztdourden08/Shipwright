// Standalone check of the Archipelia option model and player YAML writer. Not part of the game build.
//
//   golden_check <schema dir> <fixtures dir> <golden dir>
//
// <schema dir> holds options.json and options.meta.json; <fixtures dir> the <name>.json value sets; <golden dir>
// the <name>.yaml files make-golden.mjs wrote with the client-kit. Exit code 0 when everything matches.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <vector>

#include "soh/Network/Archipelia/Options/OptionSchema.h"
#include "soh/Network/Archipelia/Options/OptionValues.h"
#include "soh/Network/Archipelia/Options/PlayerYaml.h"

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
        lines.push_back(line);
    }
    return lines;
}

// Reports the first line where two texts differ.
void ReportDiff(const std::string& name, const std::string& expected, const std::string& actual) {
    const std::vector<std::string> want = SplitLines(expected);
    const std::vector<std::string> got = SplitLines(actual);
    size_t i = 0;
    while (i < want.size() && i < got.size() && want[i] == got[i]) {
        i++;
    }
    std::cout << "FAIL: " << name << " differs at line " << (i + 1) << " (expected " << expected.size() << " bytes, got "
              << actual.size() << ")\n  expected: " << (i < want.size() ? want[i] : "<end>")
              << "\n  actual:   " << (i < got.size() ? got[i] : "<end>") << "\n";
}

void Compare(Report& report, const std::string& name, const std::string& expected, const std::string& actual) {
    if (expected != actual) {
        report.failures++;
        ReportDiff(name, expected, actual);
    }
}

void CheckFixture(Report& report, const fs::path& fixturePath, const fs::path& goldenDir, const OptionSchema& schema) {
    const std::string name = fixturePath.stem().string();
    std::string text;
    report.Expect(ReadFile(fixturePath, text), name + ": cannot read the fixture");
    const Json fixture = Json::parse(text, nullptr, false);
    if (!fixture.is_object()) {
        report.Expect(false, name + ": the fixture is not a JSON object");
        return;
    }
    OptionValues values(schema);
    if (const Json* preset = JsonField(fixture, "preset")) {
        const Preset* found = schema.FindPreset(preset->get<std::string>());
        report.Expect(found != nullptr, name + ": unknown preset");
        std::vector<std::string> skipped;
        if (found != nullptr) {
            values.ApplyPreset(*found, &skipped);
        }
        for (const std::string& line : skipped) {
            std::cout << "note: " << name << ": " << line << "\n";
        }
    }
    if (const Json* given = JsonField(fixture, "values")) {
        for (const auto& [key, value] : given->items()) {
            std::string error;
            report.Expect(values.Set(key, value, &error), name + ": Set refused " + key + ": " + error);
        }
    }
    std::optional<std::string> description;
    if (const Json* node = JsonField(fixture, "description")) {
        description = node->get<std::string>();
    }
    const std::string slot = fixture.value("slot", "");
    const std::string game = fixture.value("game", "");

    const PlayerYamlResult rendered = RenderPlayerYaml(slot, game, values, schema, description);
    report.Expect(rendered.ok, name + ": render failed: " + rendered.ErrorText());
    std::string golden;
    if (!ReadFile(goldenDir / (name + ".yaml"), golden)) {
        report.Expect(false, name + ": missing golden " + (goldenDir / (name + ".yaml")).string() + " (run make-golden.mjs)");
    } else {
        Compare(report, name + ".yaml", golden, rendered.text);
    }

    // Import what was written and write it again: the second text must be the first.
    const ParsedPlayerYaml parsed = ParsePlayerYaml(rendered.text, schema);
    report.Expect(parsed.ok, name + ": import failed: " + parsed.error);
    for (const std::string& warning : parsed.warnings) {
        report.Expect(false, name + ": import warning: " + warning);
    }
    const PlayerYamlResult again = RenderPlayerYaml(parsed.slot, parsed.game, parsed.values, schema, parsed.description);
    Compare(report, name + " (import and write again)", rendered.text, again.text);
}

void CheckRefusals(Report& report, const OptionSchema& schema) {
    OptionValues values(schema);
    const std::pair<const char*, Json> refused[] = {
        { "death_link", "yes" },        { "dungeon_count", 9 },      { "dungeon_count", 2.5 },
        { "accessibility", "sideways" }, { "seed_text", 5 },          { "mystery", 1 },
        { "death_link", "random" },     { "heat_offset", -11 },      { "extra_data", Json::array() },
        { "capacity_mode", "3" },       { "dungeon_count", "5" },
        // set and list: a name that is not listed, a repeat in a set, a text instead of a list, a roll
        { "tricks_in_logic", Json::array({ "nope" }) },       { "tricks_in_logic", Json::array({ "yes", "yes" }) },
        { "tricks_in_logic", "yes" },                         { "tricks_in_logic", "random" },
        { "route", Json::array({ 1 }) },                      { "route", Json::object() },
    };
    for (const auto& [key, value] : refused) {
        std::string error;
        report.Expect(!values.Set(key, value, &error), std::string("Set should refuse ") + key + " = " + value.dump());
        report.Expect(error.rfind(key, 0) == 0, std::string("the error should start with the key: ") + error);
    }
    report.Expect(values.Set("shop_shuffle", "random"), "an own random choice is taken");
    report.Expect(values.Set("dungeon_count", 5.0), "a whole float is a whole number");
    report.Expect(values.Set("route", Json::array({ "yes", "yes" })), "a list may repeat a name");

    const OptionValues fresh(schema);
    OptionValues restored(schema);
    OptionValues changed(schema);
    changed.Set("death_link", true);
    changed.Set("extra_data", Json::parse(R"({"b":1,"a":[2]})"));
    report.Expect(restored.FromJson(changed.ToJson()), "FromJson takes ToJson");
    report.Expect(restored.ToJson() == changed.ToJson(), "ToJson and FromJson round trip");
    report.Expect(!restored.FromJson(Json::array()), "FromJson refuses a non object");
    report.Expect(fresh.DefaultIssues().empty(), "the defaults of the test schema are valid");

    const OptionValues& v = changed;
    const struct {
        const char* slot;
        const char* game;
    } badInputs[] = { { "", "G" }, { " Link", "G" }, { "Link ", "G" }, { "A name over sixteen", "G" }, { "Li{nk}", "G" },
                      { "Li\nnk", "G" }, { "Link", "name" }, { "Link", " " }, { "Link", "" } };
    for (const auto& input : badInputs) {
        report.Expect(!RenderPlayerYaml(input.slot, input.game, v, schema).ok,
               std::string("render should refuse slot \"") + input.slot + "\" game \"" + input.game + "\"");
    }
}

void CheckSchemaErrors(Report& report) {
    const char* const badSchemas[] = {
        "{", "{}", "[1]", R"([{"type":"toggle"}])", R"([{"key":"a","type":"nope"}])", R"([{"key":"a","type":"choice"}])",
        R"([{"key":"a","type":"range","range":{"min":5,"max":1}}])", R"([{"key":"a","type":"toggle"},{"key":"a","type":"text"}])",
        R"([{"key":"a","type":"set"}])", R"([{"key":"a","type":"list","names":[]}])",
        R"([{"key":"a","type":"set","names":["x","x"]}])", R"([{"key":"a","type":"set","names":["x"],"default":["y"]}])",
        R"([{"key":"a","type":"set","names":["x"],"default":["x","x"]}])",
    };
    for (const char* text : badSchemas) {
        OptionSchema schema;
        std::string error;
        report.Expect(!schema.LoadOptions(text, error) && !error.empty(), std::string("the schema should be refused: ") + text);
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cout << "usage: golden_check <schema dir> <fixtures dir> <golden dir>\n";
        return 2;
    }
    Report report;
    const fs::path schemaDir = argv[1];
    OptionSchema schema;
    std::string error;
    if (!schema.LoadFiles((schemaDir / "options.json").string(), (schemaDir / "options.meta.json").string(), error)) {
        std::cout << "cannot load the schema: " << error << "\n";
        return 2;
    }
    std::vector<fs::path> fixtures;
    std::error_code code;
    for (const auto& entry : fs::directory_iterator(argv[2], code)) {
        if (entry.path().extension() == ".json") {
            fixtures.push_back(entry.path());
        }
    }
    std::sort(fixtures.begin(), fixtures.end());
    report.Expect(!fixtures.empty(), "no fixtures found in " + std::string(argv[2]));
    for (const fs::path& fixture : fixtures) {
        CheckFixture(report, fixture, argv[3], schema);
    }
    CheckRefusals(report, schema);
    CheckSchemaErrors(report);
    report.Expect(schema.Groups().size() == 3 && schema.Presets().size() == 2, "groups and presets of the meta file");
    std::cout << (report.failures == 0 ? "OK" : "FAILED") << ": " << fixtures.size() << " fixtures, " << report.failures
              << " failure(s)\n";
    return report.failures == 0 ? 0 : 1;
}
