#include "core/ChartParser.hpp"

#include <cctype>
#include <string_view>
#include <vector>

#include "core/Types.hpp"

namespace stag {

namespace {

bool validUtf8(const std::string& text) {
  const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(text[i]); };
  std::size_t i = 0;
  while (i < text.size()) {
    const unsigned char lead = byte(i);
    if (lead < 0x80) {
      ++i;
      continue;
    }
    int extra = 0;
    unsigned int codepoint = 0;
    if (lead >= 0xC2 && lead <= 0xDF) {
      extra = 1;
      codepoint = lead & 0x1Fu;
    } else if (lead >= 0xE0 && lead <= 0xEF) {
      extra = 2;
      codepoint = lead & 0x0Fu;
    } else if (lead >= 0xF0 && lead <= 0xF4) {
      extra = 3;
      codepoint = lead & 0x07u;
    } else {
      return false;
    }
    if (i + static_cast<std::size_t>(extra) >= text.size()) {
      return false;
    }
    for (int k = 1; k <= extra; ++k) {
      const unsigned char cont = byte(i + static_cast<std::size_t>(k));
      if ((cont & 0xC0u) != 0x80u) {
        return false;
      }
      codepoint = (codepoint << 6) | (cont & 0x3Fu);
    }
    if ((extra == 2 && codepoint < 0x800) || (extra == 3 && codepoint < 0x10000) ||
        codepoint > 0x10FFFF || (codepoint >= 0xD800 && codepoint <= 0xDFFF)) {
      return false;
    }
    i += static_cast<std::size_t>(extra) + 1;
  }
  return true;
}

std::string trim(const std::string& line) {
  std::size_t begin = 0;
  std::size_t end = line.size();
  while (begin < end && line[begin] == ' ') {
    ++begin;
  }
  while (end > begin && line[end - 1] == ' ') {
    --end;
  }
  return line.substr(begin, end - begin);
}

bool hasControlChar(const std::string& text) {
  for (unsigned char c : text) {
    if (c < 0x20 || c == 0x7F) {
      return true;
    }
  }
  return false;
}

bool blank(const std::string& line) {
  for (char c : line) {
    if (c != ' ') {
      return false;
    }
  }
  return true;
}

std::vector<std::string> splitLines(const std::string& text) {
  std::vector<std::string> lines;
  std::string current;
  for (char c : text) {
    if (c == '\n') {
      lines.push_back(current);
      current.clear();
    } else {
      current.push_back(c);
    }
  }
  lines.push_back(current);
  return lines;
}

bool parseNote(const std::string& text, std::size_t& pos, std::string& out) {
  if (pos >= text.size() || text[pos] < 'A' || text[pos] > 'G') {
    return false;
  }
  out = text.substr(pos, 1);
  ++pos;
  if (pos < text.size() && (text[pos] == '#' || text[pos] == 'b')) {
    out.push_back(text[pos]);
    ++pos;
  }
  return true;
}

bool expect(std::string_view literal, const std::string& text, std::size_t& pos) {
  if (text.compare(pos, literal.size(), literal) != 0) {
    return false;
  }
  pos += literal.size();
  return true;
}

ChartParseResult fail(int line, std::string code, std::string message) {
  ChartParseResult result;
  result.line = line;
  result.code = std::move(code);
  result.message = std::move(message);
  return result;
}

bool isDigits(const std::string& text) {
  if (text.empty()) {
    return false;
  }
  for (char c : text) {
    if (!std::isdigit(static_cast<unsigned char>(c))) {
      return false;
    }
  }
  return true;
}

// Returns the canonical display label, or false when the label is unknown.
bool canonicalLabel(const std::string& raw, std::string& out) {
  const std::string label = trim(raw);
  if (label == "REFRÃO" || label == "Refrão") {
    out = "Refrão";
    return true;
  }
  if (label == "INSTRUMENTAL" || label == "Instrumental") {
    out = "Instrumental";
    return true;
  }
  if (label == "PONTE" || label == "Ponte") {
    out = "Ponte";
    return true;
  }
  for (const std::string prefix : {"VERSO", "Verso"}) {
    if (label.compare(0, prefix.size(), prefix) != 0) {
      continue;
    }
    const std::string rest = label.substr(prefix.size());
    if (rest.empty()) {
      out = "Verso";
      return true;
    }
    if (rest[0] == ' ' && isDigits(rest.substr(1))) {
      out = "Verso" + rest;
      return true;
    }
  }
  return false;
}

std::vector<std::string> splitLabels(const std::string& line) {
  std::vector<std::string> labels;
  std::string current;
  for (std::size_t i = 0; i < line.size(); ++i) {
    if (i + 2 < line.size() && line.compare(i, 3, " / ") == 0) {
      labels.push_back(current);
      current.clear();
      i += 2;
    } else {
      current.push_back(line[i]);
    }
  }
  labels.push_back(current);
  return labels;
}

bool canonicalChordLine(const std::string& line, std::string& out) {
  out.clear();
  std::size_t start = 0;
  while (start <= line.size()) {
    std::size_t end = line.find(" - ", start);
    const std::string token = trim(line.substr(start, end == std::string::npos
                                                       ? std::string::npos
                                                       : end - start));
    if (token.empty()) {
      return false;
    }
    if (!out.empty()) {
      out += " - ";
    }
    out += token;
    if (end == std::string::npos) {
      break;
    }
    start = end + 3;
  }
  return !out.empty();
}

} // namespace

bool chartFileNameAllowed(const std::string& fileName) {
  if (fileName.empty()) {
    return true;
  }
  const std::size_t dot = fileName.find_last_of('.');
  if (dot == std::string::npos) {
    return false;
  }
  std::string ext = fileName.substr(dot + 1);
  for (char& c : ext) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return ext == "txt" || ext == "md";
}

ChartParseResult parseChart(const std::string& text) {
  if (text.size() > kMaxChartBytes) {
    return fail(0, "too_large", "a cifra passa de 1 MiB");
  }
  std::string body = text;
  if (body.size() >= 3 && static_cast<unsigned char>(body[0]) == 0xEF &&
      static_cast<unsigned char>(body[1]) == 0xBB &&
      static_cast<unsigned char>(body[2]) == 0xBF) {
    body.erase(0, 3);
  }
  if (!validUtf8(body)) {
    return fail(0, "invalid_utf8", "a cifra não está em UTF-8 válido");
  }
  std::string normalized;
  normalized.reserve(body.size());
  for (std::size_t i = 0; i < body.size(); ++i) {
    if (body[i] == '\r') {
      if (i + 1 < body.size() && body[i + 1] == '\n') {
        ++i;
      }
      normalized.push_back('\n');
    } else {
      normalized.push_back(body[i]);
    }
  }

  const std::vector<std::string> lines = splitLines(normalized);
  ChartParseResult result;
  if (lines.empty() || trim(lines[0]).empty()) {
    return fail(1, "missing_title", "a linha 1 precisa do título da música");
  }
  result.song.name = trim(lines[0]);
  if (hasControlChar(result.song.name)) {
    return fail(1, "invalid_title", "o título tem caractere de controle");
  }
  if (lines.size() < 2 || trim(lines[1]).empty()) {
    return fail(2, "missing_header", "a linha 2 precisa do tom e do capo");
  }

  {
    const std::string header = trim(lines[1]);
    std::size_t pos = 0;
    std::string key;
    std::string written;
    if (!parseNote(header, pos, key) || !expect("(CAPO ", header, pos)) {
      return fail(2, "invalid_header", "use o formato F(CAPO 1 CASA) - E");
    }
    const std::size_t digitsBegin = pos;
    while (pos < header.size() && std::isdigit(static_cast<unsigned char>(header[pos]))) {
      ++pos;
    }
    const std::string digits = header.substr(digitsBegin, pos - digitsBegin);
    if (!isDigits(digits) || !expect(" CASA) - ", header, pos) ||
        !parseNote(header, pos, written) || pos != header.size()) {
      return fail(2, "invalid_header", "use o formato F(CAPO 1 CASA) - E");
    }
    const int capo = std::stoi(digits);
    if (capo < 0 || capo > 24) {
      return fail(2, "invalid_capo", "o capo vai de 0 a 24");
    }
    result.song.key = key;
    result.song.capo = capo;
    result.song.writtenKey = written;
  }

  std::size_t i = 2;
  int sceneCount = 0;
  while (i < lines.size()) {
    if (blank(lines[i])) {
      ++i;
      continue;
    }
    const int labelLine = static_cast<int>(i) + 1;
    const std::vector<std::string> rawLabels = splitLabels(trim(lines[i]));
    ++i;
    if (i >= lines.size() || blank(lines[i])) {
      return fail(labelLine, "missing_chart", "o bloco não tem linha de acorde");
    }
    std::vector<std::string> chart;
    while (i < lines.size() && !blank(lines[i])) {
      std::string chord;
      if (!canonicalChordLine(trim(lines[i]), chord)) {
        return fail(static_cast<int>(i) + 1, "empty_chord", "a linha de acorde tem um campo vazio");
      }
      chart.push_back(chord);
      ++i;
    }
    for (const std::string& raw : rawLabels) {
      std::string label;
      if (trim(raw).empty()) {
        return fail(labelLine, "empty_label", "o bloco tem um rótulo vazio");
      }
      if (!canonicalLabel(raw, label)) {
        return fail(labelLine, "unknown_label", "rótulo desconhecido: " + trim(raw));
      }
      ++sceneCount;
      if (sceneCount > kMaxScenesPerSong) {
        return fail(labelLine, "too_many_scenes",
                    "a música tem " + std::to_string(sceneCount) + " cenas; o máximo é " +
                        std::to_string(kMaxScenesPerSong));
      }
      result.song.scenes.push_back(ChartScene{label, chart});
    }
  }
  if (result.song.scenes.empty()) {
    return fail(3, "empty_chart", "a cifra não tem nenhum bloco");
  }
  result.ok = true;
  return result;
}

} // namespace stag
