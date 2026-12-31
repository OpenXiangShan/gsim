#include <cstdio>

#include "RegisterDrivenReset.h"

int main() {
  SRegisterDrivenReset dut;
  // delayed follows reset by one edge, and both registers hold their reset
  // value from the edge that sees delayed high.
  struct Cycle {
    unsigned reset, in, direct, child;
  };
  const Cycle cycles[] = {
      {0, 1, 0, 0},       {0, 2, 1, 1},       {1, 3, 2, 2},
      {1, 4, 3, 3},       {1, 5, 0x11, 0x22}, {0, 6, 0x11, 0x22},
      {0, 7, 0x11, 0x22}, {0, 8, 7, 7},       {0, 9, 8, 8},
      {1, 10, 9, 9},      {0, 11, 10, 10},    {0, 12, 0x11, 0x22},
      {0, 13, 12, 12},
  };
  bool passed = true;
  for (unsigned cycle = 0; cycle < sizeof(cycles) / sizeof(cycles[0]); ++cycle) {
    const Cycle& c = cycles[cycle];
    dut.set_reset(c.reset);
    dut.set_in(c.in);
    dut.step();
    if (dut.get_direct() != c.direct || dut.get_child() != c.child) {
      std::fprintf(stderr,
          "register-driven reset cycle %u: got %#x and %#x, expected %#x and %#x\n",
          cycle, unsigned(dut.get_direct()), unsigned(dut.get_child()), c.direct, c.child);
      passed = false;
    }
  }
  if (!passed) return 1;
  std::puts("register-driven reset: PASS");
  return 0;
}
