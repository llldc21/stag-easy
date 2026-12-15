#pragma once

#include <string>
#include <vector>

#include "core/SetlistService.hpp"

struct json_object;

namespace stag {

// Caller owns the returned object.
json_object* setlistToJson(const Setlist& setlist);
// Additive reader: unknown fields are kept in extras. Returns false only when
// root is not a JSON object.
bool setlistFromJson(json_object* root, Setlist& out, std::vector<std::string>& warnings);

} // namespace stag
