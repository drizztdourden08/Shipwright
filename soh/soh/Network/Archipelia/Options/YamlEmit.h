#pragma once

#ifdef __cplusplus

#include <string>

#include "soh/Network/Archipelia/Options/JsCompat.h"

// Hand port of the Archipelia client-kit's YAML emitter (packages/client-kit/src/yaml/emit). Block style, two
// space indent, "\n" line endings, a final newline, strict quoting. Mappings keep the order of the Json object.
// Writes only what the kit writes: null, booleans, finite numbers JavaScript spells without an exponent, strings,
// arrays and objects up to 64 levels deep.

namespace Archipelia {

// The whole document: the lines joined with "\n" plus one final "\n". False (with 'error') for a value the kit
// refuses: a number that needs an exponent or is not finite, a string that is not valid UTF-8, too deep nesting.
bool EmitYaml(const Json& value, std::string& out, std::string& error);

// One string as a key or a value: plain when the kit would leave it plain, else double quoted.
bool FormatYamlString(const std::string& text, std::string& out, std::string& error);

} // namespace Archipelia

#endif
