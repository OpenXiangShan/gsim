#include <cstdint>
#include <cstdio>

#include "SignedPadExtend.h"

int main() {
  SSignedPadExtend dut;
  dut.set_x4(0);
  dut.set_a8(0);
  dut.set_a32(0);
  dut.set_dummy12(0x123);
  dut.set_dummy64(0x123456789ABCDEF0ULL);
  dut.set_zero64(0);
  dut.set_zero100(0);

  // Exhaustively verify all 16 SInt<4> inputs for both instsPad and ENode::compute widening.
  for (unsigned raw = 0; raw < 16; ++raw) {
    const int s4 = raw < 8 ? static_cast<int>(raw) : static_cast<int>(raw) - 16;
    dut.set_x4(static_cast<uint8_t>(raw));
    dut.step();

    const unsigned exp_lt0 = s4 < 0 ? 1u : 0u;
    const unsigned exp_eq_m1 = s4 == -1 ? 1u : 0u;
    const int exp_shr = s4 >> 1;
    const int exp_div2 = s4 / 2;
    const int exp_mul2 = s4 * 2;

    if (dut.get_pad12_lt0() != exp_lt0 ||
        dut.get_pad12_eq_m1() != exp_eq_m1 ||
        static_cast<signed _BitInt(11)>(dut.get_pad12_shr()) != exp_shr ||
        static_cast<signed _BitInt(12)>(dut.get_pad12_div2()) != exp_div2 ||
        static_cast<signed _BitInt(15)>(dut.get_pad12_mul2()) != exp_mul2 ||
        static_cast<int64_t>(dut.get_pad64_val()) != static_cast<int64_t>(s4) ||
        dut.get_pad64_lt0() != exp_lt0 ||
        static_cast<signed _BitInt(100)>(dut.get_pad100_val()) != static_cast<signed _BitInt(100)>(s4) ||
        dut.get_pad100_lt0() != exp_lt0) {
      std::fprintf(stderr, "signed-pad-extend instsPad failed at s4=%d\n", s4);
      return 1;
    }

    if (dut.get_alias12_lt0() != exp_lt0 ||
        dut.get_alias12_eq_m1() != exp_eq_m1 ||
        static_cast<signed _BitInt(11)>(dut.get_alias12_shr()) != exp_shr) {
      std::fprintf(stderr, "signed-pad-extend alias12 failed at s4=%d\n", s4);
      return 1;
    }
  }

  // Verify cross-32-bit ENode::compute sign extension (SInt<8> -> SInt<64>).
  for (unsigned raw = 0; raw < 256; ++raw) {
    const int8_t s8 = static_cast<int8_t>(raw);
    dut.set_a8(static_cast<uint8_t>(raw));
    dut.step();
    if (static_cast<int64_t>(dut.get_alias64_from8()) != static_cast<int64_t>(s8) ||
        dut.get_alias64_from8_lt0() != (s8 < 0 ? 1u : 0u)) {
      std::fprintf(stderr, "signed-pad-extend alias64_from8 failed at s8=%d\n", static_cast<int>(s8));
      return 1;
    }
  }

  // Verify cross-32-bit ENode::compute sign extension (SInt<32> -> SInt<64>).
  const int32_t s32_cases[] = {
      0, 1, -1, 2, -2, 0x12345678, -0x12345678,
      INT32_MAX, INT32_MIN, INT32_MIN + 1,
  };
  for (int32_t s32 : s32_cases) {
    dut.set_a32(static_cast<uint32_t>(s32));
    dut.step();
    if (static_cast<int64_t>(dut.get_alias64_from32()) != static_cast<int64_t>(s32) ||
        dut.get_alias64_from32_lt0() != (s32 < 0 ? 1u : 0u)) {
      std::fprintf(stderr, "signed-pad-extend alias64_from32 failed at s32=%d\n", s32);
      return 1;
    }
  }

  std::puts("signed pad and sign-extend: PASS");
  return 0;
}
