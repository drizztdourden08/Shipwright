#pragma once

#ifdef __cplusplus

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>

#include "soh/Network/Archipelia/Options/OptionSchema.h"
#include "soh/Network/Archipelia/Options/OptionValues.h"
#include "soh/Network/Archipelia/Options/PlayerYaml.h"

namespace Archipelia {

// The data behind the Options page, with no ImGui in it: the schema loaded from the files that ship with the
// build, the profile's option values (kept in a CVar as JSON, saved a moment after the last change), and the
// import, export and preview of the player YAML. One instance, used from the render thread only.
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
    const OptionValues& Values() const;

    // Bumped by every change to the values; widgets and the preview use it to notice outside changes.
    uint32_t Revision() const;

    bool SetValue(const std::string& key, const Json& value, std::string& error);
    void ResetOption(const std::string& key);
    void ResetAll();
    // Resets everything, then sets what the preset names. 'message' says what was left out.
    bool ApplyPreset(const std::string& presetName, std::string& message);

    // The preset the current values are exactly equal to ("Custom" once a value differs from every preset, "Default"
    // when they are the schema defaults). Recomputed only when the values changed.
    const std::string& PresetLabel();

    std::string SlotName() const;
    void SetSlotName(const std::string& slot);

    // The YAML of the current values and slot name; recomputed only when either changed.
    const PlayerYamlResult& Preview();

    // On success the values (and the slot name, when the file has one) are replaced; 'message' lists what the
    // import left out. On failure nothing changes and 'message' holds the reason.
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
    bool previewValid_ = false;

    std::string presetLabel_;
    uint32_t presetRevision_ = 0;
    bool presetValid_ = false;
};

} // namespace Archipelia

#endif
