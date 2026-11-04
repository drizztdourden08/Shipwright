// Archipelia: the Randomizer tab's CVars read and written through the map of RandoSettingsMap.cpp.

#include "soh/Network/Archipelia/Options/RandoSettingsBridge.h"

#include <sstream>

#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>

#include "soh/Enhancements/randomizer/option.h"
#include "soh/Enhancements/randomizer/randomizerEnumStrings.h"
#include "soh/Enhancements/randomizer/settings.h"
#include "soh/Enhancements/randomizer/static_data.h"
#include "soh/SohGui/SohMenu.h"
#include "soh/cvar_prefixes.h"

namespace Archipelia {

namespace {

// The CVar the Tricks tab keeps its name tags in (SohMenuRandomizer.cpp, SaveEnabledTricks).
#define CVAR_ARCHIPELIA_ENABLED_TRICKS CVAR_RANDOMIZER_SETTING("EnabledTricks")

// A real Randomizer tab setting (the option array also holds empty slots and other categories).
const Rando::Option* FindSetting(RandomizerSettingKey key) {
    if (key < 0 || key >= RSK_MAX) {
        return nullptr;
    }
    const Rando::Option& option = Rando::Settings::GetInstance()->GetOption(key);
    if (option.GetKey() != key || option.GetCategory() != Rando::OptionCategory::Setting) {
        return nullptr;
    }
    return &option;
}

class RandomizerCVarSource : public RandoSettingSource {
  public:
    std::optional<int> Value(RandomizerSettingKey key) const override {
        const Rando::Option* option = FindSetting(key);
        return option == nullptr ? std::nullopt : std::optional<int>(option->GetOptionIndex());
    }

    bool IsDefault(RandomizerSettingKey key) const override {
        const Rando::Option* option = FindSetting(key);
        return option == nullptr || option->GetOptionIndex() == option->GetMenuOptionDefault();
    }

    std::string Name(RandomizerSettingKey key) const override {
        const Rando::Option* option = FindSetting(key);
        return option == nullptr ? std::string() : option->GetName();
    }

    std::string EnumName(RandomizerSettingKey key) const override {
        return std::string(EnumToString(key));
    }

    std::vector<std::string> EnabledTricks() const override {
        std::vector<std::string> names;
        std::stringstream tags(CVarGetString(CVAR_ARCHIPELIA_ENABLED_TRICKS, ""));
        std::string tag;
        while (std::getline(tags, tag, ',')) {
            const auto it = Rando::StaticData::trickToEnum.find(tag);
            if (it != Rando::StaticData::trickToEnum.end()) {
                names.push_back(Rando::Settings::GetInstance()->GetTrickSetting(it->second).GetName());
            }
        }
        return names;
    }
};

} // namespace

RandoReading ReadFromRandomizer(const OptionSchema& schema) {
    return ReadRandoSettings(RandomizerCVarSource(), schema);
}

std::vector<std::string> WriteToRandomizer(const OptionValues& values, const OptionSchema& schema) {
    const RandoWritePlan plan = PlanRandoWrites(values, schema);
    const auto settings = Rando::Settings::GetInstance();
    for (const RandoWrite& write : plan.writes) {
        const Rando::Option* option = FindSetting(write.key);
        if (option != nullptr && !option->GetCVarName().empty()) {
            CVarSetInteger(option->GetCVarName().c_str(), write.index);
        }
    }
    if (plan.setsTricks) {
        std::string tags;
        for (const std::string& name : plan.enabledTricks) {
            const int trick = settings->GetRandomizerTrickByName(name);
            if (trick != -1) {
                tags += settings->GetTrickSetting(static_cast<RandomizerTrick>(trick)).GetNameTag() + ",";
            }
        }
        if (tags.empty()) {
            CVarClear(CVAR_ARCHIPELIA_ENABLED_TRICKS);
        } else {
            CVarSetString(CVAR_ARCHIPELIA_ENABLED_TRICKS, tags.c_str());
        }
    }
    // What the Presets code does after it changes Randomizer CVars: re-run the option callbacks (hidden and disabled
    // rows follow their parents) and refresh the menus. Then save, as the menu does.
    settings->UpdateAllOptions();
    SohGui::UpdateMenuTricks();
    SohGui::MarkRandomizerMenusDirty();
    Ship::Context::GetRawInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
    return plan.notes;
}

} // namespace Archipelia
