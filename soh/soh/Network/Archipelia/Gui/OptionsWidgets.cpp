#include "OptionsWidgets.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <vector>

#include "soh/OTRGlobals.h"
#include "soh/Network/Archipelia/Gui/GuiText.h"
#include "soh/Network/Archipelia/Gui/OptionsRow.h"
#include "soh/SohGui/SohGui.hpp"
#include "soh/SohGui/UIWidgets.hpp"

namespace Archipelia {

using namespace UIWidgets;

// The last error of a row whose edit was refused, shown under it until the next good edit.
static std::unordered_map<std::string, std::string> sRowErrors;

static void ShowRowError(const std::string& key) {
    auto it = sRowErrors.find(key);
    if (it != sRowErrors.end() && !it->second.empty()) {
        WrappedColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", it->second.c_str());
    }
}

void SetRowError(const std::string& key, const std::string& error) {
    sRowErrors[key] = error;
}

void ClearRowError(const std::string& key) {
    sRowErrors.erase(key);
}

bool ApplyEdit(OptionsState& state, const OptionDef& def, const Json& value) {
    std::string error;
    if (state.SetValue(def.key, value, error)) {
        sRowErrors.erase(def.key);
        return true;
    }
    sRowErrors[def.key] = error;
    return false;
}

std::string OptionTitle(const OptionDef& def) {
    return def.displayName.empty() ? def.key : def.displayName;
}

// The label of a row. The full docstring (plus 'extra', e.g. what the selected choice does) is the tooltip. The row has
// no always-visible help line: that kept cutting the text, and for a choice it showed the first choice's line.
void DrawRowTitle(const OptionDef& def, const std::string& suffix, const std::string& extra) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(OptionTitle(def).c_str());
    if (!def.description.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        WrappedTooltip(extra.empty() ? def.description : def.description + "\n\n" + extra);
    }
    if (!suffix.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", suffix.c_str());
    }
}

// "closed_as_child" -> "Closed as child": the label of a choice value, which the schema gives no display name.
static std::string ChoiceLabel(const std::string& value) {
    std::string label = value;
    std::replace(label.begin(), label.end(), '_', ' ');
    const size_t first = label.find_first_not_of(' ');
    const size_t last = label.find_last_not_of(' ');
    label = first == std::string::npos ? value : label.substr(first, last - first + 1);
    if (!label.empty()) {
        label[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(label[0])));
    }
    return label;
}

static std::string Lowered(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

// The docstring of a choice row has one line per choice, "Closed - The gate ...": the line of the selected value
// ("Selected: Open - The gate ..."), empty when the docstring has none for it.
static std::string SelectedNote(const OptionDef& def, const std::string& value) {
    const std::string prefix = Lowered(ChoiceLabel(value));
    size_t start = 0;
    while (start < def.description.size()) {
        size_t end = def.description.find('\n', start);
        if (end == std::string::npos) {
            end = def.description.size();
        }
        const std::string line = def.description.substr(start, end - start);
        if (line.size() > prefix.size() + 3 && Lowered(line.substr(0, prefix.size())) == prefix &&
            line.compare(prefix.size(), 3, " - ") == 0) {
            return "Selected: " + line;
        }
        start = end + 1;
    }
    return std::string();
}

// True when a widget `width` pixels wide fits on the line after `label` (so the two can share the row).
static bool FitsAfter(const std::string& label, float width) {
    return ImGui::CalcTextSize(label.c_str()).x + ImGui::GetStyle().ItemSpacing.x + width <=
           ImGui::GetContentRegionAvail().x;
}

static std::string Label(const OptionDef& def) {
    return OptionTitle(def) + "##" + def.key;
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
    bool changed = false;
    if (Checkbox(Label(def).c_str(), &checked, CheckboxOptions().Tooltip(def.description).Color(THEME_COLOR))) {
        changed = ApplyEdit(state, def, Json(checked));
    }
    return changed;
}

static bool DrawChoice(const OptionDef& def, OptionsState& state) {
    if (def.choices.empty()) {
        return false;
    }
    std::vector<std::string> names;
    for (const OptionChoice& choice : def.choices) {
        // The combobox hides entries of one character, so short names get a trailing space.
        const std::string label = ChoiceLabel(choice.value);
        names.push_back(label.size() > 1 ? label : label + " ");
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
    // Label and box on one line when the box fits next to it.
    float width = 0.0f;
    for (const std::string& name : names) {
        width = std::max(width, ImGui::CalcTextSize(name.c_str()).x);
    }
    width += ImGui::GetFrameHeight() + ImGui::GetStyle().FramePadding.x * 2.0f;
    const bool sameLine = FitsAfter(OptionTitle(def), width);
    const std::string note = SelectedNote(def, def.choices[index].value);
    DrawRowTitle(def, std::string(), note);
    if (sameLine) {
        ImGui::SameLine();
    }
    if (Combobox<int32_t>("##" + def.key, &index, names,
                          ComboboxOptions()
                              .Tooltip(note.empty() ? def.description : def.description + "\n\n" + note)
                              .Color(THEME_COLOR)
                              .LabelPosition(LabelPositions::None))) {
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
    options.labelPosition = LabelPositions::None;
    DrawRowTitle(def);
    if (FitsAfter(OptionTitle(def), ImGui::GetFontSize() * 8.0f)) {
        ImGui::SameLine();
    }
    if (SliderInt(("##" + def.key).c_str(), &value, options)) {
        return ApplyEdit(state, def, Json(static_cast<int64_t>(value)));
    }
    return false;
}

static bool DrawTextOption(const OptionDef& def, OptionsState& state) {
    const Json* stored = state.Values().Get(def.key);
    std::string text = stored != nullptr && stored->is_string() ? stored->get<std::string>() : "";
    const bool sameLine = FitsAfter(OptionTitle(def), ImGui::GetFontSize() * 12.0f);
    DrawRowTitle(def);
    if (sameLine) {
        ImGui::SameLine();
    }
    InputOptions options = InputOptions().Tooltip(def.description).Color(THEME_COLOR);
    options.Size(ImVec2(std::min(ImGui::GetFontSize() * 20.0f, ImGui::GetContentRegionAvail().x), 0));
    options.labelPosition = LabelPositions::None;
    if (InputString(("##" + def.key).c_str(), &text, options)) {
        return ApplyEdit(state, def, Json(text));
    }
    return false;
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
