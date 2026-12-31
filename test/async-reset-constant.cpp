#include <cstdint>
#include <cstdio>

#include "AsyncResetConstant.h"

int main() {
  SAsyncResetConstant dut;
  uint8_t prev_x = 0;
  for (uint8_t x : {uint8_t{0x00}, uint8_t{0x5a}, uint8_t{0xa5}, uint8_t{0xff}}) {
    dut.set_x(x);
    dut.step();
    if (dut.get_y() != x) {
      std::fprintf(stderr, "x=0x%02x got y=0x%02x\n", x, static_cast<unsigned>(dut.get_y()));
      return 1;
    }
    if (dut.get_y_async() != prev_x || dut.get_y_sync() != prev_x) {
      std::fprintf(stderr, "x=0x%02x expected prev=0x%02x got y_async=0x%02x y_sync=0x%02x\n",
                   x, prev_x, static_cast<unsigned>(dut.get_y_async()),
                   static_cast<unsigned>(dut.get_y_sync()));
      return 1;
    }
    prev_x = x;
  }
  std::puts("async-reset-constant: PASS");
  return 0;
}
