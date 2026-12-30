#include <cstdio>

#include "AsyncResetChain.h"

int main() {
  SAsyncResetChain dut;
  // pipe holds 7 while reset is high, then shifts out its ones; bit 2 of pipe
  // resets r, which counts up from the first edge that sees that bit low.
  struct Cycle {
    unsigned reset, out;
  };
  const Cycle cycles[] = {
      {1, 5}, {1, 5}, {1, 5}, {1, 5}, {0, 5}, {0, 5}, {0, 5}, {0, 6}, {0, 7}, {0, 8},
      {1, 5}, {0, 5}, {0, 5}, {0, 5}, {0, 6},
  };
  bool passed = true;
  for (unsigned cycle = 0; cycle < sizeof(cycles) / sizeof(cycles[0]); ++cycle) {
    const Cycle& c = cycles[cycle];
    dut.set_reset(c.reset);
    dut.set_in(1);
    dut.step();
    if (dut.get_out() != c.out) {
      std::fprintf(stderr, "async reset chain cycle %u: got %u, expected %u\n",
          cycle, unsigned(dut.get_out()), c.out);
      passed = false;
    }
  }
  if (!passed) return 1;
  std::puts("async reset chain: PASS");
  return 0;
}
