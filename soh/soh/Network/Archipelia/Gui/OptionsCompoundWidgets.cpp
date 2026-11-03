// The option rows that hold more than one value: dicts (edited as JSON text) and sets or lists of names.
#include <algorithm>
#include <cctype>
#include <unordered_map>
#include <vector>

#include "soh/SohGui/SohGui.hpp"
#include "soh/SohGui/UIWidgets.hpp"
#include "soh/Network/Archipelia/Gui/OptionsRow.h"
#include "soh/Network/Archipelia/Gui/OptionsWidgets.h"

namespace Archipelia {

using namespace UIWidgets;

// Per dict option: the text in the edit box and the value it was last synced with.
struct DictEditState {
    std::string text;
    std::string synced;
};
static std::unordered_map<std::string, DictEditState> sDictEdits;

static std::string DictSummary(const Json* value) {
    if (value == nullptr || !value->is_object()) {
        return "(no value)";
    }
    if (value->empty()) {
        return "{} (empty)";
    }
    std::string summary = value->dump();
    if (summary.size() > 90) {
        summary = summary.substr(0, 87) + "...";
    }
    return summary;
}

bool DrawDict(const OptionDef& def, OptionsState& state) {
    bool changed = false;
    const Json* stored = state.Values().Get(def.key);
    DrawRowTitle(def);
    ImGui::TextDisabled("%s", DictSummary(stored).c_str());
    if (ImGui::TreeNode(("Edit as text##" + def.key).c_str())) {
        DictEditState& edit = sDictEdits[def.key];
        const std::string current = stored != nullptr ? stored->dump(2) : "{}";
        // Follow changes made elsewhere (preset, import, reset) unless the box is being typed in.
        if (edit.synced != current && !ImGui::IsAnyItemActive()) {
            edit.text = current;
            edit.synced = current;
            ClearRowError(def.key);
        }
        if (InputMultiline(("##edit" + def.key).c_str(), edit.text, ImVec2(-1, ImGui::GetTextLineHeight() * 6), false,
                           true)) {
            Json parsed;
            std::string error;
            if (!ParseJsonText(edit.text, def.key.c_str(), parsed, error)) {
                SetRowError(def.key, error);
            } else if (ApplyEdit(state, def, parsed)) {
                const Json* applied = state.Values().Get(def.key);
                edit.synced = applied != nullptr ? applied->dump(2) : "{}";
                changed = true;
            }
        }
        ImGui::TreePop();
    }
    return changed;
}

// Per set or list option: the text in its filter box.
static std::unordered_map<std::string, std::string> sNameFilters;

static std::string Lowered(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

static bool ListHas(const Json* list, const std::string& name) {
    if (list == nullptr || !list->is_array()) {
        return false;
    }
    return std::any_of(list->begin(), list->end(),
                       [&](const Json& item) { return item.is_string() && item.get<std::string>() == name; });
}

// The list after every name in 'touched' was selected or (when 'select' is false) cleared. A set is rebuilt in the
// order of the row's names; a list keeps the order it has and gains new names at the end.
static Json WithNames(const OptionDef& def, const Json* stored, const std::vector<std::string>& touched, bool select) {
    Json kept = Json::array();
    if (stored != nullptr && stored->is_array()) {
        for (const Json& item : *stored) {
            const bool cleared = !select && item.is_string() &&
                                 std::find(touched.begin(), touched.end(), item.get<std::string>()) != touched.end();
            if (!cleared) {
                kept.push_back(item);
            }
        }
    }
    for (const std::string& name : touched) {
        if (select && !ListHas(&kept, name)) {
            kept.push_back(name);
        }
    }
    if (def.kind != OptionKind::Set) {
        return kept;
    }
    Json ordered = Json::array();
    for (const std::string& name : def.names) {
        if (ListHas(&kept, name)) {
            ordered.push_back(name);
        }
    }
    return ordered;
}

bool DrawNameList(const OptionDef& def, OptionsState& state) {
    const Json* stored = state.Values().Get(def.key);
    const size_t count = stored != nullptr && stored->is_array() ? stored->size() : 0;
    DrawRowTitle(def, std::to_string(count) + " of " + std::to_string(def.names.size()) + " selected");

    std::string& filter = sNameFilters[def.key];
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Filter");
    ImGui::SameLine();
    InputOptions filterOptions =
        InputOptions().Tooltip("Show only the names that contain this text.").Color(THEME_COLOR);
    filterOptions.Size(ImVec2(ImGui::GetFontSize() * 12.0f, 0));
    InputString("##filter", &filter, filterOptions);

    const std::string needle = Lowered(filter);
    std::vector<size_t> shown;
    for (size_t i = 0; i < def.names.size(); i++) {
        if (needle.empty() || Lowered(def.names[i]).find(needle) != std::string::npos) {
            shown.push_back(i);
        }
    }
    std::vector<std::string> touched;
    bool select = false;
    ImGui::SameLine();
    if (Button("Select shown", ButtonOptions().Size(Sizes::Inline).Color(THEME_COLOR))) {
        select = true;
        for (const size_t i : shown) {
            touched.push_back(def.names[i]);
        }
    }
    ImGui::SameLine();
    if (Button("Clear shown", ButtonOptions().Size(Sizes::Inline).Color(THEME_COLOR))) {
        for (const size_t i : shown) {
            touched.push_back(def.names[i]);
        }
    }

    if (ImGui::BeginChild("##names", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 10.0f), true)) {
        for (const size_t i : shown) {
            bool on = ListHas(stored, def.names[i]);
            const std::string label = def.names[i] + "##" + std::to_string(i);
            if (Checkbox(label.c_str(), &on, CheckboxOptions().Color(THEME_COLOR))) {
                select = on;
                touched.assign(1, def.names[i]);
            }
        }
        if (shown.empty()) {
            ImGui::TextDisabled("No name matches the filter.");
        }
    }
    ImGui::EndChild();

    // Applied after the loop: the new value replaces the stored one the loop was reading.
    return !touched.empty() && ApplyEdit(state, def, WithNames(def, stored, touched, select));
}

} // namespace Archipelia
