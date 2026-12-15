#pragma once

#include <string>

struct json_object;

namespace stag {

// -1 when version is missing or not an integer.
int documentVersion(json_object* root);

// Migrates root in place to kPresetVersion. Fails on a missing or future version
// without changing the document.
bool migrateToCurrent(json_object* root, std::string& error);

} // namespace stag
