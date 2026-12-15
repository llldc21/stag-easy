#pragma once

#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

namespace stag::test {

inline int failures = 0;

inline std::filesystem::path tempDir(const std::string& name) {
  const std::filesystem::path dir = std::filesystem::temp_directory_path() /
                                   ("stag-easy-" + name + "-" + std::to_string(::getpid()));
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  std::filesystem::create_directories(dir, ec);
  return dir;
}

inline void begin(const char* name) {
  std::printf("[TEST] %s\n", name);
}

inline int summary() {
  if (failures == 0) {
    std::printf("all tests passed\n");
    return 0;
  }
  std::printf("%d check(s) failed\n", failures);
  return 1;
}

} // namespace stag::test

#define CHECK(cond)                                                                       \
  do {                                                                                    \
    if (!(cond)) {                                                                        \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);        \
      ++stag::test::failures;                                                             \
    }                                                                                     \
  } while (0)

#define CHECK_NEAR(actual, expected, eps)                                                  \
  do {                                                                                    \
    const double actual_ = (actual);                                                       \
    const double expected_ = (expected);                                                   \
    if (std::abs(actual_ - expected_) > (eps)) {                                           \
      std::fprintf(stderr, "%s:%d: CHECK_NEAR failed: %s = %.6f, expected %.6f\n",         \
                   __FILE__, __LINE__, #actual, actual_, expected_);                       \
      ++stag::test::failures;                                                             \
    }                                                                                     \
  } while (0)

namespace stag::test {
void runCoreTests();
void runCifraTests();
void runIoTests();
} // namespace stag::test
