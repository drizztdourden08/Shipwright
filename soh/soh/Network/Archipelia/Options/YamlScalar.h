#pragma once

#ifdef __cplusplus

#include <string>

#include "soh/Network/Archipelia/Options/JsCompat.h"

// Scalars of the YAML subset YamlParse reads.

namespace Archipelia {

// Plain scalar to a typed value, the YAML 1.1 way PyYAML does: ""/~/null -> null, true/false/yes/no/on/off (the
// usual cases) -> boolean, decimal / 0x hex / 0-prefixed octal -> integer, a number with a dot -> float, else text.
// 'text' is already trimmed and has no comment.
Json ResolveYamlScalar(const std::string& text);

// Reads the quoted scalar that starts at text[start] (a ' or a "), all on this line. On success 'end' is the index
// after the closing quote and 'out' the unescaped text.
bool ParseQuotedScalar(const std::string& text, size_t start, size_t& end, std::string& out, std::string& error);

// Index after the closing quote of the quoted scalar at text[start], or npos when it does not close on this line.
size_t EndOfQuoted(const std::string& text, size_t start);

// Spaces and tabs off both ends.
std::string TrimYaml(const std::string& text);

// True for a text that starts an anchor, alias, tag or block scalar (&, *, !, |, >), which are not supported.
bool StartsYamlReserved(const std::string& text);
std::string YamlReservedMessage(const std::string& text);

} // namespace Archipelia

#endif
