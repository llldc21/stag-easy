#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace stag {

inline constexpr std::size_t kMaxChartBytes = 1024 * 1024;

struct ChartScene {
  std::string label;
  std::vector<std::string> chart;
};

// One song read from a chord chart. key/capo/writtenKey stay separate: the capo
// is never applied to the key or to a layer transpose.
struct ParsedChart {
  std::string name;
  std::string key;
  int capo = 0;
  std::string writtenKey;
  std::vector<ChartScene> scenes;
};

struct ChartParseResult {
  bool ok = false;
  int line = 0;
  std::string code;
  std::string message;
  ParsedChart song;
};

// Pure parser: any thread. Stops at the first error and reports its line.
ChartParseResult parseChart(const std::string& text);

// True for .txt/.md (case-insensitive) and for an empty name (pasted text).
bool chartFileNameAllowed(const std::string& fileName);

} // namespace stag
