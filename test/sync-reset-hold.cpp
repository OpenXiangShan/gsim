#include <cstdio>

#include "SyncResetHold.h"

int main() {
  SSyncResetHold dut;
  bool passed = true;
  unsigned checks = 0;
  auto stage = [&](unsigned reset, unsigned en, unsigned data,
                   unsigned expected_zero, unsigned expected_nonzero) {
    dut.set_clock(1);
    dut.set_reset(reset);
    dut.set_en(en);
    dut.set_data(data);
    for (unsigned cycle = 0; cycle < 8; ++cycle) {
      dut.step();
      // Check settled stages independently of the model's update latency.
      if (cycle < 3) continue;
      unsigned zero = dut.get_zero();
      unsigned nonzero = dut.get_nonzero();
      ++checks;
      if (zero != expected_zero || nonzero != expected_nonzero) {
        std::fprintf(stderr,
                     "reset=%u en=%u data=%02x cycle=%u: got %02x/%02x, expected %02x/%02x\n",
                     reset, en, data, cycle, zero, nonzero, expected_zero, expected_nonzero);
        passed = false;
      }
    }
  };

  stage(1, 0, 0, 0, 0xa5);
  stage(0, 1, 0x2a, 0x2a, 0x2a);
  stage(0, 0, 0, 0x2a, 0x2a);
  // A write during reset must not survive in the pending register value.
  stage(1, 1, 0x55, 0, 0xa5);
  stage(0, 0, 0, 0, 0xa5);
  stage(0, 1, 0xc3, 0xc3, 0xc3);
  stage(0, 0, 0, 0xc3, 0xc3);
  // Also exercise a reset with writes disabled.
  stage(1, 0, 0x55, 0, 0xa5);
  stage(0, 0, 0, 0, 0xa5);

  if (!passed) return 1;
  std::printf("synchronous reset hold: PASS (%u checks)\n", checks);
  return 0;
}
