#include <cstdint>
#include <cstdio>

#include "RegDrivenReset.h"

static bool check(const char* label, uint16_t got, uint16_t expected) {
  if (got != expected) {
    std::fprintf(stderr, "%s: got %u expected %u\n", label, got, expected);
    return false;
  }
  return true;
}

int main() {
  SRegDrivenReset dut;
  dut.set_data(42);

  // Cycle 0: clear both reset-driver registers while data=42 is staged into $NEXT.
  dut.set_clear(1);
  dut.set_req_sync(0);
  dut.set_req_async(0);
  dut.step();
  if (!check("c0 sync", dut.get_out_sync(), 0) || !check("c0 async", dut.get_out_async(), 0)) return 1;

  // Cycle 1: r_sync/r_async capture data=42 and settle on outputs.
  dut.set_clear(0);
  dut.step();
  if (!check("c1 sync", dut.get_out_sync(), 42) || !check("c1 async", dut.get_out_async(), 42)) return 1;

  // Cycle 2: raise both req signals; q_sync$NEXT and q_async$NEXT become 1.
  dut.set_req_sync(1);
  dut.set_req_async(1);
  dut.step();
  if (!check("c2 sync", dut.get_out_sync(), 42) || !check("c2 async", dut.get_out_async(), 42)) return 1;

  // Cycle 3: q_async updates 0->1 inside subStep0 and immediately asserts async reset
  // even with no ordinary consumer of q_async. q_sync updates to 1 after resetAll().
  dut.step();
  if (!check("c3 sync", dut.get_out_sync(), 42) || !check("c3 async", dut.get_out_async(), 2)) return 1;

  // Cycle 4: resetAll() sees q_sync=1 and must immediately activate out_sync (no 1-cycle lag).
  dut.step();
  if (!check("c4 sync", dut.get_out_sync(), 1) || !check("c4 async", dut.get_out_async(), 2)) return 1;

  // Cycles 5-6: drop both req signals; q_sync and q_async drain through $NEXT.
  dut.set_req_sync(0);
  dut.set_req_async(0);
  dut.step();
  if (!check("c5 sync", dut.get_out_sync(), 1) || !check("c5 async", dut.get_out_async(), 2)) return 1;
  dut.step();
  if (!check("c6 sync", dut.get_out_sync(), 1) || !check("c6 async", dut.get_out_async(), 2)) return 1;

  // Cycle 7: both resets are released and outputs recover to constant data=42.
  dut.step();
  if (!check("c7 sync", dut.get_out_sync(), 42) || !check("c7 async", dut.get_out_async(), 42)) return 1;

  std::puts("reg-driven-reset: PASS");
  return 0;
}
