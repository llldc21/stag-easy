#include "harness.hpp"

int main() {
  stag::test::runCoreTests();
  stag::test::runCifraTests();
  stag::test::runIoTests();
  return stag::test::summary();
}
