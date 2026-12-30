#include <cstdint>
#include <cstdio>

#include "AsyncResetConstant.h"

int main() {
  SAsyncResetConstant dut;
  for (uint8_t x : {uint8_t{0x00}, uint8_t{0x5a}, uint8_t{0xa5}, uint8_t{0xff}}) {
    dut.set_x(x);
    dut.step();
    if (dut.get_y() != x) {
      std::fprintf(stderr, "x=0x%02x got y=0x%02x\n", x, static_cast<unsigned>(dut.get_y()));
      return 1;
    }
  }
  std::puts("async-reset-constant: PASS");
  return 0;
}
