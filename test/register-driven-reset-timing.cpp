#include <cstdio>

#include "RegisterDrivenResetTiming.h"

int main() {
  SRegisterDrivenResetTiming dut;
  // killed is high from the edge that sees reset or kill, and value is reset
  // one edge later. in rests, so only the reset can wake up the logic.
  struct Cycle {
    unsigned reset, kill, out;
  };
  const Cycle cycles[] = {
      {0, 0, 0},    {0, 0, 5},    {0, 1, 5},    {0, 1, 5},    {0, 1, 0x11},
      {0, 0, 0x11}, {0, 0, 0x11}, {0, 0, 5},    {0, 0, 5},    {1, 0, 5},
      {1, 0, 0x11}, {0, 0, 0x11}, {0, 0, 5},    {0, 0, 5},
  };
  bool passed = true;
  for (unsigned cycle = 0; cycle < sizeof(cycles) / sizeof(cycles[0]); ++cycle) {
    const Cycle& c = cycles[cycle];
    dut.set_reset(c.reset);
    dut.set_kill(c.kill);
    dut.set_in(5);
    dut.step();
    if (dut.get_out() != c.out) {
      std::fprintf(stderr, "register-driven reset timing cycle %u: got %#x, expected %#x\n",
          cycle, unsigned(dut.get_out()), c.out);
      passed = false;
    }
  }
  if (!passed) return 1;
  std::puts("register-driven reset timing: PASS");
  return 0;
}
