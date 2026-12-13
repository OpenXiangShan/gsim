#include <cstdint>
#include <cstdio>

#include "SignedHead.h"

int main() {
  SSignedHead dut;
  dut.set_x16(0);
  dut.set_x12(0);
  dut.set_x100(0);

  // Exhaustively verify SInt<16> (all 65536 values) and SInt<12> (all 4096 values).
  for (unsigned v = 0; v < 65536; ++v) {
    const unsigned v12 = v & 0xFFFu;
    dut.set_x16(static_cast<uint16_t>(v));
    dut.set_x12(static_cast<uint16_t>(v12));
    dut.step();

    const unsigned exp_h16_8 = v >> 8;
    const unsigned exp_h16_4 = v >> 12;
    const unsigned exp_h12_4 = v12 >> 8;
    const unsigned exp_h12_8_pad16 = v12 >> 4;

    if (dut.get_h16_8() != exp_h16_8) {
      std::fprintf(stderr, "signed-head h16_8 failed: x16=0x%04x expected=0x%02x actual=0x%02x\n",
                   v, exp_h16_8, static_cast<unsigned>(dut.get_h16_8()));
      return 1;
    }
    if (dut.get_h16_4() != exp_h16_4) {
      std::fprintf(stderr, "signed-head h16_4 failed: x16=0x%04x expected=0x%02x actual=0x%02x\n",
                   v, exp_h16_4, static_cast<unsigned>(dut.get_h16_4()));
      return 1;
    }
    if (dut.get_h12_4() != exp_h12_4) {
      std::fprintf(stderr, "signed-head h12_4 failed: x12=0x%03x expected=0x%02x actual=0x%02x\n",
                   v12, exp_h12_4, static_cast<unsigned>(dut.get_h12_4()));
      return 1;
    }
    if (dut.get_h12_8_pad16() != exp_h12_8_pad16) {
      std::fprintf(stderr, "signed-head h12_8_pad16 failed: x12=0x%03x expected=0x%04x actual=0x%04x\n",
                   v12, exp_h12_8_pad16, static_cast<unsigned>(dut.get_h12_8_pad16()));
      return 1;
    }
  }

  // Verify wide _BitInt(128) SInt<100> head extraction (both narrow uint8_t and wide non-power-of-two UInt<70>).
  using U128 = unsigned _BitInt(128);
  const U128 mask100 = (U128(1) << 100) - 1;
  const U128 sign100 = U128(1) << 99;
  const U128 pat_hi = (U128(0xAB) << 92) | (U128(0x123456789ABCDEF0ULL) << 28) | U128(0x5A5A5A5U);
  const U128 pat_lo = (U128(0x5C) << 92) | (U128(0xFEDCBA9876543210ULL) << 28) | U128(0xA5A5A5AU);
  const U128 wide_cases[] = {
      U128(0),
      U128(1),
      mask100,           // SInt<100>(-1)
      sign100,           // SInt<100>(MIN)
      sign100 - 1,       // SInt<100>(MAX)
      sign100 + 1,
      pat_hi & mask100,  // negative pattern
      pat_lo & mask100,  // positive pattern
  };

  for (U128 raw : wide_cases) {
    dut.set_x100(raw);
    dut.step();
    const uint8_t exp_h100_8 = static_cast<uint8_t>((raw & mask100) >> 92);
    const U128 exp_h100_70 = (raw & mask100) >> 30;
    if (dut.get_h100_8() != exp_h100_8) {
      std::fprintf(stderr, "signed-head h100_8 failed: expected=0x%02x actual=0x%02x\n",
                   static_cast<unsigned>(exp_h100_8), static_cast<unsigned>(dut.get_h100_8()));
      return 1;
    }
    if (dut.get_h100_70() != exp_h100_70) {
      std::fprintf(stderr, "signed-head h100_70 failed\n");
      return 1;
    }
  }

  std::puts("signed head: PASS");
  return 0;
}
