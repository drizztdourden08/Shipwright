#pragma once

#ifdef __cplusplus

#include <cstdint>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

// Small helpers that reproduce the JavaScript behaviour the Archipelia client-kit relies on (number to text,
// whitespace, integer checks), so the C++ player YAML writer matches the kit byte for byte.

namespace Archipelia {

// ordered_json keeps the key order of the file, like a JavaScript object does (the kit's emitter writes keys in
// insertion order). Known difference: JavaScript lists integer-like keys ("12") first; this does not.
using Json = nlohmann::ordered_json;

// Strict UTF-8 decode. False for overlong forms, surrogates (including lone ones), values past U+10FFFF and
// truncated sequences.
bool DecodeUtf8(const std::string& text, std::vector<char32_t>& out);
void AppendUtf8(char32_t codePoint, std::string& out);

// The characters String.prototype.trim removes.
bool IsJsWhitespace(char32_t codePoint);

// Parses text without throwing. 'what' names the document in the error ("options.json").
bool ParseJsonText(const std::string& text, const char* what, Json& out, std::string& error);

// The member of an object, or nullptr when the value is not an object or lacks the key.
const Json* JsonField(const Json& object, const char* key);

// Number.isInteger on a JSON number (2.0 counts). False for non numbers and values past int64.
bool JsonIntegral(const Json& value, int64_t& out);

// A JSON number as a double. False for non numbers.
bool JsonToDouble(const Json& value, double& out);

// String(number) for the numbers the YAML writer accepts. False (and 'out' holds the JavaScript spelling) when
// the number is not finite or JavaScript would write it with an exponent, which the kit refuses.
bool FormatJsNumber(double value, std::string& out);

// FormatJsNumber for a JSON number; integers are written as they are.
bool FormatJsonNumber(const Json& value, std::string& out);

// Number(text) for the texts a numeric choice holds. False when the result would be NaN.
bool ParseJsNumber(const std::string& text, double& out);

// The kit's describeValue: a short spelling of a value for error messages.
std::string DescribeValue(const Json& value);

} // namespace Archipelia

#endif
