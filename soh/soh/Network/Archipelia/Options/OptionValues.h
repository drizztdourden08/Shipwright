#pragma once

#ifdef __cplusplus

#include <map>
#include <string>
#include <vector>

#include "soh/Network/Archipelia/Options/OptionSchema.h"

namespace Archipelia {

// The current value of every option of a schema. Starts at the schema defaults. Values are held in the form
// CheckOptionValue gives (a choice is its value text), whatever the caller passed in. The schema must outlive
// the OptionValues.
class OptionValues {
  public:
    explicit OptionValues(const OptionSchema& schema);

    // Refuses (returns false, fills 'error' when given) an unknown key or a value the option does not take:
    // a non boolean toggle, a number outside the range or not whole, a choice that is not listed, and so on.
    bool Set(const std::string& key, const Json& value, std::string* error = nullptr);
    // The stored value, or nullptr when the option has no value (it has no default and was never set).
    const Json* Get(const std::string& key) const;
    // Back to the schema default (or to no value when the row has none).
    void Reset(const std::string& key);
    void ResetAll();

    // Sets every value the preset gives over the current values (options the preset does not name keep theirs;
    // call ResetAll first for a clean start). Entries that are not rows of the schema (common Archipelago
    // options) or that the option refuses are left out and described in 'skipped'. Returns how many were set.
    size_t ApplyPreset(const Preset& preset, std::vector<std::string>* skipped = nullptr);

    // Rows whose default in the schema is not a value the row takes (they start with no value).
    const std::vector<std::string>& DefaultIssues() const;

    // {key: value} for every option that has a value, in schema order. For the per profile save.
    Json ToJson() const;
    // Starts from the defaults, then sets each member of 'json'. Members that are unknown or refused are described
    // in 'problems' and skipped. False (nothing changed) when 'json' is not an object.
    bool FromJson(const Json& json, std::vector<std::string>* problems = nullptr);

  private:
    const OptionSchema* schema_;
    std::map<std::string, Json> values_;
    std::vector<std::string> defaultIssues_;
};

} // namespace Archipelia

#endif
