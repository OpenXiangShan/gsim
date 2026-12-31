#include <cstdint>
#include <cstdio>

#include "VariadicCat.h"

#ifdef UINT_CONCAT2
#error A small constant prefix must stay unshifted in a wide concatenation
#endif

int main() {
  SVariadicCat dut;
  using U128 = unsigned _BitInt(128);
  using U320 = unsigned _BitInt(320);
  for (unsigned word = 0; word <= 0xffff; ++word) {
    unsigned a = word >> 12, b = (word >> 8) & 15, c = (word >> 4) & 15, d = word & 15;
    unsigned s = word & 31;
    U128 x = ((U128)(0x8967452301abcdefULL ^ word) << 64) | (0xfedcba9876543210ULL + word);
    dut.set_a(a);
    dut.set_b(b);
    dut.set_c(c);
    dut.set_d(d);
    dut.set_s(s);
    dut.set_x(x);
    dut.step();

    if (dut.get_nested() != word || dut.get_folded() != 0xabc) return 1;
    if (dut.get_mixed() != ((a << 13) | (22 << 8) | (b << 4))) return 2;
    if (dut.get_signedBits() != ((a << 12) | (s << 7) | (6 << 4) | d)) return 3;
    if (dut.get_wide() != (((U320)0x9d << 256) | a)) return 4;
    if (dut.get_truncated() != (word & 0x3ff) || dut.get_single() != (c & 7)) return 5;
    if (dut.get_matched() != (word == 0xabcd) || dut.get_shifted() != (word == 0xabcd)) return 6;
    if (dut.get_adjacent() != ((word >> 8) == 0xab)) return 7;
    if (dut.get_overlapping() != (((a << 2) | b) == 0x2b)) return 8;
    if (dut.get_upper() != ((a << 20) | (x >> 108))) return 9;
    if (dut.get_middle() != ((x << 20) | (b << 16) | (c << 12) | (d << 4) | (x >> 124))) return 10;
    if (dut.get_lower() != (x << 4)) return 11;
    U320 joined = ((U320)dut.get_upper() << 256) | ((U320)dut.get_middle() << 128) | dut.get_lower();
    if (dut.get_restored() != (((U320)13 << 272) | (joined >> 8))) return 12;
    if (dut.get_sparse() != (((U320)1 << 260) | a)) return 13;
    if (dut.get_nonzeroPrefix() != (((U128)0xfedcba9876543210ULL << 5) | 0x10 | a)) return 14;
  }
  std::puts("variadic cat: PASS");
  return 0;
}
