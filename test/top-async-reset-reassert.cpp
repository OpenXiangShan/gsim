#include <cstdint>
#include <cstdio>

#include "TopAsyncResetReassert.h"

int main() {
  STopAsyncResetReassert dut;
  dut.set_data(42);
  for (int cycle = 0; cycle < 15; ++cycle) {
    const uint8_t rst = (cycle == 0 || cycle == 10 || cycle == 11) ? 1 : 0;
    dut.set_rst(rst);
    dut.step();
    const uint16_t exp_async = rst ? 2 : 42;
    const uint16_t exp_sync = rst ? 5 : 42;
    if (dut.get_out_async() != exp_async || dut.get_out_sync() != exp_sync ||
        dut.get_out_rst() != rst) {
      std::fprintf(stderr, "cycle %d rst=%u: async=%u(%u) sync=%u(%u) out_rst=%u\n",
                   cycle, rst, dut.get_out_async(), exp_async,
                   dut.get_out_sync(), exp_sync, dut.get_out_rst());
      return 1;
    }
  }
  std::puts("top-async-reset-reassert: PASS");
  return 0;
}
