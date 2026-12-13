#include <cstdint>
#include <cstdio>

#include "SignedSubMixedWidth.h"

int main() {
  SSignedSubMixedWidth dut;
  dut.set_a64(0);
  dut.set_b8(0);
  dut.set_b32(0);
  dut.set_dummy64(0x1122334455667788ULL);
  dut.set_a100(0);
  dut.set_dummy100(0);

  using S65 = signed _BitInt(65);
  using S100 = signed _BitInt(100);
  using S101 = signed _BitInt(101);
  using U128 = unsigned _BitInt(128);

  const int64_t a64_cases[] = {
      0, 1, -1, 100, -100, INT64_MAX, INT64_MIN,
  };
  const int8_t b8_cases[] = {
      0, 1, -1, 42, -42, INT8_MAX, INT8_MIN,
  };
  const int32_t b32_cases[] = {
      0, 1, -1, 0x12345678, -0x12345678, INT32_MAX, INT32_MIN,
  };

  for (int64_t a64 : a64_cases) {
    dut.set_a64(static_cast<uint64_t>(a64));
    for (int8_t b8 : b8_cases) {
      dut.set_b8(static_cast<uint8_t>(b8));
      for (int32_t b32 : b32_cases) {
        dut.set_b32(static_cast<uint32_t>(b32));
        dut.step();

        const S65 exp_64_8 = S65(a64) - S65(b8);
        const S65 exp_64_32 = S65(a64) - S65(b32);
        const S65 exp_8_64 = S65(b8) - S65(a64);
        const S65 exp_32_64 = S65(b32) - S65(a64);

        if (static_cast<S65>(dut.get_sub64_8()) != exp_64_8 ||
            static_cast<S65>(dut.get_sub64_32()) != exp_64_32 ||
            static_cast<S65>(dut.get_sub8_64()) != exp_8_64 ||
            static_cast<S65>(dut.get_sub32_64()) != exp_32_64) {
          std::fprintf(stderr, "signed-sub-mixed-width 64-bit failed: a64=%lld b8=%d b32=%d\n",
                       static_cast<long long>(a64), static_cast<int>(b8), b32);
          return 1;
        }
      }
    }
  }

  const S100 a100_cases[] = {
      S100(0), S100(1), S100(-1),
      (S100(1) << 98) + S100(0x12345),
      -(S100(1) << 98) - S100(0x54321),
  };
  for (S100 a100 : a100_cases) {
    dut.set_a100(static_cast<U128>(a100));
    for (int32_t b32 : b32_cases) {
      dut.set_b32(static_cast<uint32_t>(b32));
      dut.step();
      const S101 exp = S101(a100) - S101(b32);
      if (static_cast<S101>(dut.get_sub100_32()) != exp) {
        std::fprintf(stderr, "signed-sub-mixed-width 100-bit failed: b32=%d\n", b32);
        return 1;
      }
    }
  }

  std::puts("signed mixed-width subtraction: PASS");
  return 0;
}
