#include <cstdint>
#include <cstdio>

#include "SignedShrOvershift.h"

static bool check(const char* name, uint64_t value, unsigned expected, unsigned actual) {
  if (actual == expected) return true;
  std::fprintf(stderr, "%s: input=0x%llx expected=%u actual=%u\n",
               name, static_cast<unsigned long long>(value), expected, actual);
  return false;
}

int main() {
  SSignedShrOvershift dut;
  for (unsigned value = 0; value < 256; ++value) {
    dut.set_value(value);
    dut.set_unsigned_in(value);
    dut.step();
    unsigned sign = value >> 7;
    if (!check("below", value, sign, dut.get_below() & 1) ||
        !check("at", value, sign, dut.get_at() & 1) ||
        !check("beyond", value, sign, dut.get_beyond() & 1) ||
        !check("extended", value, sign ? 255 : 0, dut.get_extended()) ||
        !check("unsigned_at", value, 0, dut.get_unsigned_at()) ||
        !check("unsigned_beyond", value, 0, dut.get_unsigned_beyond()) ||
        !check("unsigned_cat", value, value, dut.get_unsigned_cat()) ||
        !check("nested", value, value == 0 || sign, dut.get_nested() & 1) ||
        !check("element", value, (value & 1) || sign, dut.get_element() & 1)) return 1;
    for (unsigned i = 0; i < 20; ++i) {
      if (!check("split", value, (sign << 3) | (i % 8), dut.get_split()[i]) ||
          !check("split_low", value, value ^ i, dut.get_split_low()[i])) return 1;
    }
  }

  if (!check("constant_at", 0, 1, dut.get_constant_at() & 1) ||
      !check("constant_beyond", 0, 1, dut.get_constant_beyond() & 1)) return 1;

  const uint64_t values[] = {0, 1, UINT64_C(0x7fffffffffffffff),
                             UINT64_C(0x8000000000000000), UINT64_MAX};
  for (uint64_t value : values) {
    dut.set_wide(value);
    dut.set_wide100(static_cast<unsigned _BitInt(128)>(value) << 36);
    dut.step();
    unsigned sign = value >> 63;
    if (!check("wide_at", value, sign, dut.get_wide_at() & 1) ||
        !check("wide_beyond", value, sign, dut.get_wide_beyond() & 1) ||
        !check("wide100_at", value, sign, dut.get_wide100_at() & 1) ||
        !check("wide100_beyond", value, sign, dut.get_wide100_beyond() & 1) ||
        !check("indexed[0]", value, !sign, dut.get_indexed()[0]) ||
        !check("indexed[1]", value, sign, dut.get_indexed()[1])) return 1;
  }

  std::puts("signed shr overshift: PASS");
  return 0;
}
