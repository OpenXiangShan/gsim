#include <cstdint>
#include <cstdio>

#include "ChainedSyncReset.h"

static bool check(const char* label, uint16_t got, uint16_t expected) {
  if (got != expected) {
    std::fprintf(stderr, "%s: got %u expected %u\n", label, got, expected);
    return false;
  }
  return true;
}

int main() {
  SChainedSyncReset dut;
  dut.set_data(42);
  dut.set_clear(0);
  dut.set_req1(1);
  dut.set_req2(1);
  dut.set_req_a(0);

  // Cycle 0: stage q1$NEXT=q2$NEXT=qc$NEXT=1, r/rc/ra$NEXT=42.
  dut.step();
  // Cycle 1: q1=q2=qc=1, qa=0, r=rc=ra=42.
  dut.step();
  if (!check("c1 q1", dut.get_out_q1(), 1) || !check("c1 q2", dut.get_out_q2(), 1) ||
      !check("c1 qc", dut.get_out_qc(), 1) || !check("c1 qa", dut.get_out_qa(), 0) ||
      !check("c1 r", dut.get_out_r(), 42) || !check("c1 rc", dut.get_out_rc(), 42) ||
      !check("c1 ra", dut.get_out_ra(), 42)) {
    return 1;
  }

  // Cycle 2: assert clear with pre-edge q1=q2=qc=1, qa=0.
  // Synchronous resets must all sample pre-edge values: q2 resets to 0 (sees q1=1),
  // r resets to 5 (sees q2=1), rc resets to 7 (sees qc=1), while qa transitions
  // 0->1 via $NEXT staging and triggers async reset on ra=9.
  dut.set_clear(1);
  dut.set_req1(0);
  dut.step();
  if (!check("c2 q1", dut.get_out_q1(), 1) || !check("c2 q2", dut.get_out_q2(), 0) ||
      !check("c2 r", dut.get_out_r(), 5) || !check("c2 qc", dut.get_out_qc(), 0) ||
      !check("c2 rc", dut.get_out_rc(), 7) || !check("c2 qa", dut.get_out_qa(), 1) ||
      !check("c2 ra", dut.get_out_ra(), 9)) {
    return 1;
  }

  // Cycle 3: release clear; q1 drains to 0, qc rises back to 1, qa drains to 0,
  // and r/rc resume capturing constant data=42.
  dut.set_clear(0);
  dut.step();
  if (!check("c3 q1", dut.get_out_q1(), 0) || !check("c3 q2", dut.get_out_q2(), 0) ||
      !check("c3 r", dut.get_out_r(), 42) || !check("c3 qc", dut.get_out_qc(), 1) ||
      !check("c3 rc", dut.get_out_rc(), 42) || !check("c3 qa", dut.get_out_qa(), 0)) {
    return 1;
  }

  // Cycle 4: async reset is fully released and ra returns to constant data=42.
  dut.step();
  if (!check("c4 ra", dut.get_out_ra(), 42)) return 1;

  std::puts("chained-sync-reset: PASS");
  return 0;
}
