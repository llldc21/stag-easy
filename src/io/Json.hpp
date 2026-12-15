#pragma once

#include <json-c/json.h>

#include <string>

namespace stag::json {

// Borrowed-pointer helpers. They never take ownership of obj.

inline bool has(json_object* obj, const char* key) {
  json_object* value = nullptr;
  return obj && json_object_object_get_ex(obj, key, &value);
}

inline json_object* get(json_object* obj, const char* key) {
  json_object* value = nullptr;
  if (obj && json_object_object_get_ex(obj, key, &value)) {
    return value;
  }
  return nullptr;
}

inline int getInt(json_object* obj, const char* key, int fallback) {
  json_object* value = get(obj, key);
  return value && json_object_is_type(value, json_type_int) ? static_cast<int>(json_object_get_int64(value))
                                                           : fallback;
}

inline double getDouble(json_object* obj, const char* key, double fallback) {
  json_object* value = get(obj, key);
  if (!value) {
    return fallback;
  }
  if (json_object_is_type(value, json_type_double) || json_object_is_type(value, json_type_int)) {
    return json_object_get_double(value);
  }
  return fallback;
}

inline bool getBool(json_object* obj, const char* key, bool fallback) {
  json_object* value = get(obj, key);
  return value && json_object_is_type(value, json_type_boolean) ? json_object_get_boolean(value) != 0
                                                               : fallback;
}

inline std::string getString(json_object* obj, const char* key, const std::string& fallback) {
  json_object* value = get(obj, key);
  const char* text = value ? json_object_get_string(value) : nullptr;
  return text ? std::string(text) : fallback;
}

// Owns a json-c object and releases it once.
struct Owned {
  json_object* raw = nullptr;

  Owned() = default;
  explicit Owned(json_object* object) : raw(object) {}
  ~Owned() { reset(); }

  Owned(const Owned&) = delete;
  Owned& operator=(const Owned&) = delete;

  Owned(Owned&& other) noexcept : raw(other.raw) { other.raw = nullptr; }
  Owned& operator=(Owned&& other) noexcept {
    if (this != &other) {
      reset();
      raw = other.raw;
      other.raw = nullptr;
    }
    return *this;
  }

  void reset() {
    if (raw) {
      json_object_put(raw);
      raw = nullptr;
    }
  }

  json_object* get() const { return raw; }
  explicit operator bool() const { return raw != nullptr; }
};

} // namespace stag::json
