#include "OptionsWidgets.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <vector>

#include "soh/OTRGlobals.h"
#include "soh/SohGui/SohGui.hpp"
#include "soh/SohGui/UIWidgets.hpp"

namespace Archipelia {

using namespace UIWidgets;

// The last error of a row whose edit was refused, shown under it until the next good edit.
static std::unordered_map<std::string, std::string> sRowErrors;

static void ShowRowError(const std::string& key) {
    auto it = sRowErrors.find(key);
    if (it != sRowErrors.end() && !it->second.empty()) {
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", it->second.c_str());
    }
}

// Applies an edit and records or clears the row's error.
static bool ApplyEdit(OptionsState& state, const OptionDef& def, const Json& value) {
    std::string error;
    if (state.SetValue(def.key, value, error)) {
        sRowErrors.erase(def.key);
        return true;
    }
    sRowErrors[def.key] = error;
    return false;
}

// Label text safe to hand to the widgets that treat it as a printf format.
static std::string FormatSafe(const std::string& text) {
    std::string out;
    for (char c : text) {
        out += c;
        if (c == '%') {
            out += '%';
        }
    }
    return out;
}

static std::string Label(const OptionDef& def) {
    return (def.displayName.empty() ? def.key : def.displayName) + "##" + def.key;
}

static int ResizeCallback(ImGuiInputTextCallbackData* data) {
    if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        auto* text = static_cast<std::string*>(data->UserData);
        text->resize(data->BufTextLen);
        data->Buf = text->data();
    }
    return 0;
}

bool InputMultiline(const char* id, std::string& text, const ImVec2& size, bool readOnly, bool monospace) {
    ImFont* font = monospace && OTRGlobals::Instance != nullptr ? OTRGlobals::Instance->fontMono : nullptr;
    if (font != nullptr) {
        ImGui::PushFont(font);
    }
    PushStyleInput(THEME_COLOR);
    ImGuiInputTextFlags flags = ImGuiInputTextFlags_CallbackResize;
    if (readOnly) {
        flags |= ImGuiInputTextFlags_ReadOnly;
    }
    const bool edited = ImGui::InputTextMultiline(id, text.data(), text.capacity() + 1, size, flags, ResizeCallback, &text);
    PopStyleInput();
    if (font != nullptr) {
        ImGui::PopFont();
    }
    return edited && !readOnly;
}

static bool DrawToggle(const OptionDef& def, OptionsState& state) {
    const Json* stored = state.Values().Get(def.key);
    bool checked = stored != nullptr && stored->is_boolean() && stored->get<bool>();
    if (Checkbox(Label(def).c_str(), &checked, CheckboxOptions().Tooltip(def.description).Color(THEME_COLOR))) {
        return ApplyEdit(state, def, Json(checked));
    }
    return false;
}

static bool DrawChoice(const OptionDef& def, OptionsState& state) {
    if (def.choices.empty()) {
        return false;
    }
    std::vector<std::string> names;
    for (const OptionChoice& choice : def.choices) {
        // The combobox hides entries of one character, so short names get a trailing space.
        names.push_back(choice.value.size() > 1 ? choice.value : choice.value + " ");
    }
    int32_t index = 0;
    const Json* stored = state.Values().Get(def.key);
    if (stored != nullptr && stored->is_string()) {
        for (size_t i = 0; i < def.choices.size(); i++) {
            if (def.choices[i].value == stored->get<std::string>()) {
                index = static_cast<int32_t>(i);
                break;
            }
        }
    }
    if (Combobox<int32_t>(Label(def), &index, names,
                          ComboboxOptions().Tooltip(def.description).Color(THEME_COLOR))) {
        return ApplyEdit(state, def, Json(def.choices[index].value));
    }
    return false;
}

static int32_t ClampToInt(double value) {
    const double lo = static_cast<double>(std::numeric_limits<int32_t>::min());
    const double hi = static_cast<double>(std::numeric_limits<int32_t>::max());
    return static_cast<int32_t>(std::clamp(value, lo, hi));
}

static bool DrawRange(const OptionDef& def, OptionsState& state) {
    double current = def.rangeMin;
    const Json* stored = state.Values().Get(def.key);
    if (stored != nullptr) {
        JsonToDouble(*stored, current);
    }
    const int32_t low = ClampToInt(def.rangeMin);
    const int32_t high = ClampToInt(def.rangeMax);
    int32_t value = std::clamp(ClampToInt(current), low, high);
    // TODO: the schema has no named values for ranges yet (Archipelago's "special range names"); when it does,
    // list them under the slider and let a click set the matching number.
    IntSliderOptions options = IntSliderOptions().Min(low).Max(high).Step(1).Tooltip(def.description).Color(THEME_COLOR);
    if (SliderInt((FormatSafe(def.displayName.empty() ? def.key : def.displayName) + "##" + def.key).c_str(), &value,
                  options)) {
        return ApplyEdit(state, def, Json(static_cast<int64_t>(value)));
    }
    return false;
}

static bool DrawTextOption(const OptionDef& def, OptionsState& state) {
    const Json* stored = state.Values().Get(def.key);
    std::string text = stored != nullptr && stored->is_string() ? stored->get<std::string>() : "";
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted((def.displayName.empty() ? def.key : def.displayName).c_str());
    Tooltip(def.description);
    InputOptions options = InputOptions().Tooltip(def.description).Color(THEME_COLOR);
    options.Size(ImVec2(ImGui::GetFontSize() * 20.0f, 0));
    if (InputString(("##" + def.key).c_str(), &text, options)) {
        return ApplyEdit(state, def, Json(text));
    }
    return false;
}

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

static bool DrawDict(const OptionDef& def, OptionsState& state) {
    bool changed = false;
    const Json* stored = state.Values().Get(def.key);
    ImGui::TextUnformatted((def.displayName.empty() ? def.key : def.displayName).c_str());
    Tooltip(def.description);
    ImGui::TextDisabled("%s", DictSummary(stored).c_str());
    if (ImGui::TreeNode(("Edit as text##" + def.key).c_str())) {
        DictEditState& edit = sDictEdits[def.key];
        const std::string current = stored != nullptr ? stored->dump(2) : "{}";
        // Follow changes made elsewhere (preset, import, reset) unless the box is being typed in.
        if (edit.synced != current && !ImGui::IsAnyItemActive()) {
            edit.text = current;
            edit.synced = current;
            sRowErrors.erase(def.key);
        }
        if (InputMultiline(("##edit" + def.key).c_str(), edit.text, ImVec2(-1, ImGui::GetTextLineHeight() * 6), false,
                           true)) {
            Json parsed;
            std::string error;
            if (!ParseJsonText(edit.text, def.key.c_str(), parsed, error)) {
                sRowErrors[def.key] = error;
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

// A set or list: a filter box, buttons for the names shown, and a scrollable checklist of every allowed name.
static bool DrawNameList(const OptionDef& def, OptionsState& state) {
    const Json* stored = state.Values().Get(def.key);
    const size_t count = stored != nullptr && stored->is_array() ? stored->size() : 0;
    ImGui::TextUnformatted((def.displayName.empty() ? def.key : def.displayName).c_str());
    Tooltip(def.description);
    ImGui::SameLine();
    ImGui::TextDisabled("%zu of %zu selected", count, def.names.size());

    std::string& filter = sNameFilters[def.key];
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Filter");
    ImGui::SameLine();
    InputOptions filterOptions =
        InputOptions().Tooltip("Show only the names that contain this text.").Color(THEME_COLOR);
    filterOptions.Size(ImVec2(ImGui::GetFontSize() * 14.0f, 0));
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

bool DrawOptionWidget(const OptionDef& def, OptionsState& state) {
    ImGui::PushID(def.key.c_str());
    bool changed = false;
    switch (def.kind) {
        case OptionKind::Toggle:
            changed = DrawToggle(def, state);
            break;
        case OptionKind::Choice:
            changed = DrawChoice(def, state);
            break;
        case OptionKind::Range:
            changed = DrawRange(def, state);
            break;
        case OptionKind::Text:
            changed = DrawTextOption(def, state);
            break;
        case OptionKind::Dict:
            changed = DrawDict(def, state);
            break;
        case OptionKind::Set:
        case OptionKind::List:
            changed = DrawNameList(def, state);
            break;
    }
    ShowRowError(def.key);
    ImGui::PopID();
    ImGui::Spacing();
    return changed;
}

} // namespace Archipelia
