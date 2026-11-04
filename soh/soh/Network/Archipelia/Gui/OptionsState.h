#pragma once

#ifdef __cplusplus

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "soh/Network/Archipelia/Options/OptionSchema.h"
#include "soh/Network/Archipelia/Options/OptionValues.h"
#include "soh/Network/Archipelia/Options/PlayerYaml.h"
#include "soh/Network/Archipelia/Options/RandoSettingsMap.h"

namespace Archipelia {

// The data behind the Options page, with no ImGui in it: the schema loaded from the files that ship with the
// build, the profile's Archipelago-only option values (kept in a CVar as JSON, saved a moment after the last
// change), and the import, export and preview of the player YAML. The game options are not kept here: the YAML takes
// them from the Randomizer tab (Options/RandoSettingsBridge.h). One instance, used from the render thread only.
class OptionsState {
  public:
    static OptionsState& Instance();

    // Loads the schema and the saved values on the first call (and again after Reload). Never throws; when the
    // schema cannot be read Ready() stays false and LoadError() says why.
    void EnsureLoaded();
    void Reload();
    // Writes the values out when a change has waited long enough. Call once per frame.
    void Tick();

    bool Ready() const;
    const std::string& LoadError() const;
    const OptionSchema& Schema() const;
    // The values of the Archipelago-only rows (the others hold a stale copy that the YAML never uses).
    const OptionValues& Values() const;
    // The rows the Randomizer tab does not feed, in schema order: the ones the Options page lets the player edit.
    const std::vector<std::string>& ArchipelagoOnlyKeys() const;

    // Bumped by every change to the values; widgets and the preview use it to notice outside changes.
    uint32_t Revision() const;

    bool SetValue(const std::string& key, const Json& value, std::string& error);
    void ResetOption(const std::string& key);
    // Back to the schema defaults for the Archipelago-only rows (the Randomizer tab is not touched).
    void ResetAll();

    std::string SlotName() const;
    void SetSlotName(const std::string& slot);

    // The YAML of the current values, the Randomizer tab's settings and the slot name; re-rendered only when one of
    // them changed. Reads the Randomizer tab on every call, so it never shows a stale game option.
    const PlayerYamlResult& Preview();
    // The Randomizer tab's settings as of the last Preview(): the settings the apworld cannot represent that are not
    // at their default (display names).
    const std::vector<std::string>& IgnoredSettings();
    // The player's values with the Randomizer tab's settings merged in: what the YAML is made from.
    bool MergedValues(OptionValues& out);

    // On success the Archipelago-only values (and the slot name, when the file has one) are replaced and the
    // Randomizer tab is set to the file's game options; 'message' lists what the import left out. On failure nothing changes and 'message' holds the reason.
    bool ImportYamlText(const std::string& text, std::string& message);
    bool ImportYamlFile(const std::string& path, std::string& message);
    bool ExportYamlText(std::string& text, std::string& message);
    bool ExportYamlFile(const std::string& path, std::string& message);

  private:
    void LoadSchema();
    void LoadSavedValues();
    void MarkChanged();
    void Save();

    bool attempted_ = false;
    std::string loadError_;
    std::unique_ptr<OptionSchema> schema_;
    std::unique_ptr<OptionValues> values_;
    uint32_t revision_ = 0;

    bool dirty_ = false;
    std::chrono::steady_clock::time_point lastChange_;

    PlayerYamlResult preview_;
    uint32_t previewRevision_ = 0;
    std::string previewSlot_;
    RandoReading previewReading_;
    bool previewValid_ = false;
    std::vector<std::string> apOnlyKeys_;
};

} // namespace Archipelia

#endif
