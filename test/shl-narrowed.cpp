#include <cstdio>

#include "ShlNarrowed.h"

int main() {
  SShlNarrowed dut;
  // Only partly_used depends on w. The other outputs only use zeros that the shifts insert.
  for (unsigned x = 0; x < 512; x++) {
    for (unsigned w = 0; w < 8; w++) {
      dut.set_x(x);
      dut.set_w(w);
      dut.step();
      const unsigned actual[4] = {dut.get_constant_operand(), dut.get_input_operand(), dut.get_large_amount(), dut.get_partly_used()};
      const unsigned expected[4] = {x & 1, x & 3, x & 15, ((w << 6) ^ x) & 255};
      for (int i = 0; i < 4; i++) {
        if (actual[i] != expected[i]) {
          std::printf("x = %u, w = %u, output %d: %u, expected %u\n", x, w, i, actual[i], expected[i]);
          return 1;
        }
      }
    }
  }
  std::puts("shl narrowed: PASS");
  return 0;
}
