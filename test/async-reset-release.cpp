#include <cstdio>

#include "AsyncResetRelease.h"

int main() {
  SAsyncResetRelease dut;
  // p uses an asynchronous reset, q a synchronous one; both must match.
  struct Cycle {
    unsigned reset, value;
  };
  const Cycle cycles[] = {
      {1, 3}, {1, 3}, {1, 3}, {1, 3}, {1, 3}, {1, 3}, {1, 3}, {1, 3}, {1, 3}, {1, 3},
      {0, 2}, {0, 0}, {0, 0}, {0, 0}, {0, 0},
      {1, 3}, {0, 2}, {0, 0},
  };
  bool passed = true;
  for (unsigned cycle = 0; cycle < sizeof(cycles) / sizeof(cycles[0]); ++cycle) {
    const Cycle& c = cycles[cycle];
    dut.set_reset(c.reset);
    dut.step();
    if (dut.get_p() != c.value || dut.get_q() != c.value) {
      std::fprintf(stderr, "async reset release cycle %u: got p=%u q=%u, expected %u\n",
          cycle, unsigned(dut.get_p()), unsigned(dut.get_q()), c.value);
      passed = false;
    }
  }
  if (!passed) return 1;
  std::puts("async reset release: PASS");
  return 0;
}
