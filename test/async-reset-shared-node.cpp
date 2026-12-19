#include <cstdio>

#include "AsyncResetSharedNode.h"

int main() {
  SAsyncResetSharedNode dut;
  // r is held at 5 while bit 2 of pipe is set, then counts up; out = r + that bit.
  const unsigned expected[10] = {6, 6, 6, 6, 6, 6, 5, 6, 7, 8};
  dut.set_in(1);
  for (int cycle = 0; cycle < 10; cycle++) {
    dut.set_reset(cycle < 4);
    dut.step();
    if (dut.get_out() != expected[cycle]) {
      std::printf("cycle %d: out = %u, expected %u\n", cycle, (unsigned)dut.get_out(), expected[cycle]);
      return 1;
    }
  }
  std::puts("async reset shared node: PASS");
  return 0;
}
