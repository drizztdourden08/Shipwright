#pragma once

#ifdef __cplusplus

#include <string>

#include "soh/Network/Archipelia/Gui/OptionsState.h"
#include "soh/Network/Archipelia/Options/OptionSchema.h"

// What the option row widgets share (OptionsWidgets.cpp and OptionsCompoundWidgets.cpp). Not for other files.
namespace Archipelia {

// Applies an edit and records or clears the row's error. True when the value was accepted.
bool ApplyEdit(OptionsState& state, const OptionDef& def, const Json& value);
void SetRowError(const std::string& key, const std::string& error);
void ClearRowError(const std::string& key);

// The display name of the option, else its key.
std::string OptionTitle(const OptionDef& def);

// The label of a row ('suffix' dimmed after it). No help line: the full docstring is the tooltip, followed by 'extra'
// (what the selected choice does) when it is given.
void DrawRowTitle(const OptionDef& def, const std::string& suffix = std::string(),
                  const std::string& extra = std::string());

bool DrawDict(const OptionDef& def, OptionsState& state);
// A set or list: a filter box, buttons for the names shown, and a scrollable checklist of every allowed name.
bool DrawNameList(const OptionDef& def, OptionsState& state);

} // namespace Archipelia

#endif
