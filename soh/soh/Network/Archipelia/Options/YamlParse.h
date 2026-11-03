#pragma once

#ifdef __cplusplus

#include <string>

#include "soh/Network/Archipelia/Options/JsCompat.h"

// A minimal YAML reader for player files: the subset the writer emits plus what people write by hand (see
// ParsePlayerYaml in PlayerYaml.h for the list of what is and is not read). Mapping keys are always text; their
// order is kept. Does not use yaml-cpp.

namespace Archipelia {

// Parses one document into a Json tree. On failure returns false and 'error' reads "line N: ...". An empty
// document gives null.
bool ParseYaml(const std::string& text, Json& out, std::string& error);

} // namespace Archipelia

#endif
