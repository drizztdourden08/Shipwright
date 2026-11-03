#pragma once

#ifdef __cplusplus

#include <string>

#include "soh/Network/Archipelia/Options/OptionSchema.h"

// Port of the client-kit's per option value checks (validateOptions with allowUnknown and allowRoll off).

namespace Archipelia {

// Checks 'value' against the row and gives the form OptionValues keeps ('stored'):
//   toggle  a boolean                 choice  the choice's value text (a number or boolean is spelled out; the
//   range   a whole number in range           word "random", any case, picks the row's own random choice)
//   text    a string                  dict    an object
//   set     an array of listed names, none twice       list  the same, repeats allowed
// A "random" roll is refused for rows that have no random choice of their own. On failure 'error' holds a
// message that starts with the option key.
bool CheckOptionValue(const OptionDef& def, const Json& value, Json& stored, std::string& error);

// Turns a stored value into the value the player YAML holds: a numeric choice becomes a number and the row's own
// random choice becomes its id (so "random" is written as the number the world gave it); the rest is unchanged.
bool ToYamlValue(const OptionDef& def, const Json& stored, Json& out, std::string& error);

} // namespace Archipelia

#endif
