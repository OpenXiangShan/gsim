#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>

#include "InitZeroState.h"

static bool checkAllZero(SInitZeroState* dut, const char* phase) {
  const uint64_t regs[] = {
      dut->r0, dut->r1, dut->r2, dut->r3, dut->r4, dut->r5, dut->r6, dut->r7,
      dut->r8, dut->r9, dut->r10, dut->r11, dut->r12, dut->r13, dut->r14, dut->r15,
  };
  const uint64_t nexts[] = {
      dut->r0$NEXT, dut->r1$NEXT, dut->r2$NEXT, dut->r3$NEXT,
      dut->r4$NEXT, dut->r5$NEXT, dut->r6$NEXT, dut->r7$NEXT,
      dut->r8$NEXT, dut->r9$NEXT, dut->r10$NEXT, dut->r11$NEXT,
      dut->r12$NEXT, dut->r13$NEXT, dut->r14$NEXT, dut->r15$NEXT,
  };
  const uint64_t outs[] = {
      dut->get_out0(), dut->get_out1(), dut->get_out2(), dut->get_out3(),
      dut->get_out4(), dut->get_out5(), dut->get_out6(), dut->get_out7(),
      dut->get_out8(), dut->get_out9(), dut->get_out10(), dut->get_out11(),
      dut->get_out12(), dut->get_out13(), dut->get_out14(), dut->get_out15(),
  };
  for (int i = 0; i < 16; ++i) {
    if (regs[i] != 0 || nexts[i] != 0 || outs[i] != 0) {
      std::fprintf(stderr, "%s r%d nonzero: r=0x%llx next=0x%llx out=0x%llx\n", phase, i,
                   static_cast<unsigned long long>(regs[i]),
                   static_cast<unsigned long long>(nexts[i]),
                   static_cast<unsigned long long>(outs[i]));
      return false;
    }
  }
  return true;
}

int main() {
  alignas(SInitZeroState) unsigned char buf[sizeof(SInitZeroState)];
  std::memset(buf, 0xaa, sizeof(buf));
  SInitZeroState* dut = new (buf) SInitZeroState();
  bool ok = checkAllZero(dut, "init");
  dut->set_d(0);
  dut->step();
  ok = ok && checkAllZero(dut, "step");
  dut->~SInitZeroState();
  if (!ok) return 1;
  std::puts("init-zero-state: PASS");
  return 0;
}
