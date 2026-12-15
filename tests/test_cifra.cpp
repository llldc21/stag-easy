#include <string>

#include "core/ChartParser.hpp"
#include "core/SetlistService.hpp"
#include "core/Types.hpp"
#include "harness.hpp"

namespace stag::test {

namespace {

const char* kExample =
    "Seja exaltado\n"
    "F(CAPO 1 CASA) - E\n"
    "\n"
    "Verso 1\n"
    "A - E\n"
    "A - E\n"
    "A - C#m - B\n"
    "\n"
    "Verso 2\n"
    "A - E\n"
    "A - E\n"
    "A - C#m - B\n"
    "\n"
    "Refrão\n"
    "A - E\n"
    "A - E\n"
    "A - C#m - B\n"
    "\n"
    "Verso 3\n"
    "E - B - C#m - A\n"
    "E - B\n"
    "\n"
    "Verso 4\n"
    "E - B - C#m - A\n"
    "E - B\n"
    "\n"
    "Instrumental\n"
    "A - E - B - C#m\n"
    "\n"
    "Ponte\n"
    "B - C#m - A\n"
    "B - C#m - A\n";

void checkExample() {
  begin("ChartParser: example gives 7 scenes, key F, capo 1, written E");
  const ChartParseResult parsed = parseChart(kExample);
  CHECK(parsed.ok);
  CHECK(parsed.song.name == "Seja exaltado");
  CHECK(parsed.song.key == "F");
  CHECK(parsed.song.capo == 1);
  CHECK(parsed.song.writtenKey == "E");
  CHECK(parsed.song.scenes.size() == 7);
  const std::vector<std::string> labels = {"Verso 1", "Verso 2", "Refrão", "Verso 3",
                                          "Verso 4", "Instrumental", "Ponte"};
  for (std::size_t i = 0; i < labels.size() && i < parsed.song.scenes.size(); ++i) {
    CHECK(parsed.song.scenes[i].label == labels[i]);
  }
  CHECK(parsed.song.scenes[2].chart == parsed.song.scenes[0].chart);
  CHECK(parsed.song.scenes[2].chart == parsed.song.scenes[1].chart);
  CHECK(parsed.song.scenes[3].chart == parsed.song.scenes[4].chart);
  CHECK(parsed.song.scenes[6].chart.size() == 2);
}

void checkErrors() {
  begin("ChartParser: line errors");
  ChartParseResult bad = parseChart("Song\nF(CAPO 1 CASA) - E\nVerso 1\nA - E\n");
  CHECK(bad.ok);
  bad = parseChart("Song\nG(CAPO 1 CASA) - E\nVerso 1\nA - E\n");
  CHECK(bad.ok); // G is a valid note
  bad = parseChart("Song\nF(CAPO 25 CASA) - E\nVerso 1\nA - E\n");
  CHECK(!bad.ok);
  CHECK(bad.line == 2);
  bad = parseChart("Song\nF(CAPO 1 CASA)\nVerso 1\nA - E\n");
  CHECK(!bad.ok);
  CHECK(bad.line == 2);
  bad = parseChart("\nF(CAPO 1 CASA) - E\nVerso 1\nA - E\n");
  CHECK(!bad.ok);
  CHECK(bad.line == 1);
  bad = parseChart("Song\nF(CAPO 1 CASA) - E\nINTRO\nA - E\n");
  CHECK(!bad.ok);
  CHECK(bad.line == 3);
  bad = parseChart("Song\nF(CAPO 1 CASA) - E\nVerso 1\n\nA - E\n");
  CHECK(!bad.ok);
  CHECK(bad.line == 3);
  bad = parseChart("Song\nF(CAPO 1 CASA) - E\nVerso 1\nA -  - E\n");
  CHECK(!bad.ok);
  CHECK(bad.line == 4);
  bad = parseChart("Song\nF(CAPO 1 CASA) - E\nA - E\n");
  CHECK(!bad.ok);
  CHECK(bad.line == 3);
}

void checkLimits() {
  begin("ChartParser: 16 scenes pass, 17 fail, labels not blocks count");
  std::string sixteen = "Song\nF(CAPO 0 CASA) - E\n\n";
  for (int i = 0; i < 16; ++i) {
    sixteen += "Verso " + std::to_string(i) + "\nA - E\n\n";
  }
  CHECK(parseChart(sixteen).ok);

  std::string seventeen = sixteen + "Ponte\nA - E\n";
  ChartParseResult tooMany = parseChart(seventeen);
  CHECK(!tooMany.ok);
  CHECK(tooMany.message.find("17") != std::string::npos);
  CHECK(tooMany.message.find("16") != std::string::npos);

  // 4 blocks x 5 labels = 20 scenes.
  std::string multi = "Song\nF(CAPO 0 CASA) - E\n\n";
  for (int b = 0; b < 4; ++b) {
    multi += "Verso 1 / Verso 2 / Verso 3 / Verso 4 / Verso 5\nA - E\n\n";
  }
  CHECK(!parseChart(multi).ok);

  // 17 blocks x 1 label = 17 scenes.
  std::string blocks;
  for (int i = 0; i < 17; ++i) {
    blocks += "Verso " + std::to_string(i) + "\nA - E\n\n";
  }
  CHECK(!parseChart("Song\nF(CAPO 0 CASA) - E\n\n" + blocks).ok);
}

void checkEncoding() {
  begin("ChartParser: BOM, CRLF and size");
  std::string text = kExample;
  std::string crlf;
  for (char c : text) {
    if (c == '\n') {
      crlf += "\r\n";
    } else {
      crlf.push_back(c);
    }
  }
  const ChartParseResult plain = parseChart(text);
  const ChartParseResult windows = parseChart("\xEF\xBB\xBF" + crlf);
  CHECK(plain.ok);
  CHECK(windows.ok);
  CHECK(windows.song.scenes.size() == plain.song.scenes.size());
  CHECK(windows.song.scenes[0].chart == plain.song.scenes[0].chart);

  CHECK(!parseChart(std::string("\xFF\xFE") + text).ok);
  CHECK(!parseChart(std::string(kMaxChartBytes + 1, 'A')).ok);
}

void checkFileName() {
  begin("ChartParser: .txt and .md accepted, others refused");
  CHECK(chartFileNameAllowed(""));
  CHECK(chartFileNameAllowed("cifra.txt"));
  CHECK(chartFileNameAllowed("CIFRA.MD"));
  CHECK(!chartFileNameAllowed("cifra.pdf"));
  CHECK(!chartFileNameAllowed("cifra.docx"));
}

void checkSetlistModel() {
  begin("Setlist: appendSong 127/128 and legacy scenes");
  Setlist list;
  for (int i = 0; i < kMaxSongsPerSetlist - 1; ++i) {
    SetlistEntry entry;
    entry.name = "M" + std::to_string(i);
    entry.scene = "Verso 1";
    std::string error;
    CHECK(appendSong(list, entry, error));
  }
  SetlistEntry last;
  last.name = "M127";
  last.scene = "Verso 1";
  std::string error;
  CHECK(appendSong(list, last, error));
  CHECK(!appendSong(list, last, error));
  CHECK(list.entries.size() == static_cast<std::size_t>(kMaxSongsPerSetlist));

  Setlist legacy;
  SetlistEntry old;
  old.scene = "Refrão";
  legacy.entries.push_back(old);
  normalizeSetlist(legacy);
  CHECK(legacy.entries[0].scenes.size() == 1);
  CHECK(legacy.entries[0].scenes[0].label == "Refrão");

  SetlistEntry fromChart;
  fromChart.scenes.resize(static_cast<std::size_t>(kMaxScenesPerSong) + 1);
  Setlist emptyList;
  error.clear();
  CHECK(!appendSong(emptyList, fromChart, error));
}

} // namespace

void runCifraTests() {
  checkExample();
  checkErrors();
  checkLimits();
  checkEncoding();
  checkFileName();
  checkSetlistModel();
}

} // namespace stag::test
