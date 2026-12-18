#include <cstdio>

#include "AsyncResetHold.h"

int main() {
  SAsyncResetHold dut;
  struct Stage {
    unsigned reset, en, data;
  };
  const Stage stages[] = {
      {1, 0, 0x00}, {0, 1, 0x2a}, {0, 0, 0x00}, {1, 1, 0x55}, {1, 1, 0xc3}, {0, 0, 0x00},
      {0, 1, 0x55}, {1, 0, 0x00}, {0, 0, 0x00}, {0, 1, 0x00}, {1, 1, 0x55}, {0, 1, 0x55},
  };
  // Reference: reset is sampled at the edge of the step that sets it, like the
  // synchronous twins s0/s1; en/data reach the register at the following edge.
  unsigned zero = 0, nonzero = 0, prevEn = 0, prevData = 0;
  bool passed = true;
  for (unsigned stage = 0; stage < sizeof(stages) / sizeof(stages[0]); ++stage) {
    const Stage& s = stages[stage];
    dut.set_reset(s.reset);
    dut.set_en(s.en);
    dut.set_data(s.data);
    for (unsigned cycle = 0; cycle < 8; ++cycle) {
      dut.set_clock(1);
      dut.step();
      dut.set_clock(0);
      if (s.reset) {
        zero = 0x00;
        nonzero = 0xa5;
      } else if (prevEn) {
        zero = nonzero = prevData;
      }
      prevEn = s.en;
      prevData = s.data;
      if (dut.get_zero() != zero || dut.get_nonzero() != nonzero ||
          dut.get_zero_sync() != zero || dut.get_nonzero_sync() != nonzero) {
        std::fprintf(stderr, "async reset stage %u cycle %u: got %02x/%02x sync %02x/%02x, expected %02x/%02x\n",
            stage, cycle, unsigned(dut.get_zero()), unsigned(dut.get_nonzero()),
            unsigned(dut.get_zero_sync()), unsigned(dut.get_nonzero_sync()), zero, nonzero);
        passed = false;
      }
    }
  }
  if (!passed) return 1;
  std::puts("async reset: PASS");
  return 0;
}
