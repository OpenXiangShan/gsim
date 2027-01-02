#include "SignedReductions.h"
#include <cstdio>

using U = unsigned _BitInt(256);

unsigned reduce(U value, unsigned width) {
  unsigned all = 1, any = 0, parity = 0;
  for (unsigned bit = 0; bit < width; ++bit) {
    unsigned next = static_cast<unsigned>((value >> bit) & 1);
    all &= next;
    any |= next;
    parity ^= next;
  }
  return (all << 2) | (any << 1) | parity;
}

template <int Width, typename Get>
bool check_width(SSignedReductions &dut, Get get) {
  const U mask = ~U(0) >> (256 - Width);
  bool passed = true;
  auto check = [&](U value) {
    dut.set_value(value);
    dut.step();
    const unsigned expected = reduce(value, Width);
    const unsigned actual = get();
    const unsigned x8 = static_cast<unsigned>(value & 0xff), y8 = static_cast<unsigned>((value >> 8) & 0xff);
    const unsigned sum = (x8 ^ 0x80) + (y8 ^ 0x80) - 0x100;  // both sign-extended, modulo 2^9 in reduce()
    const unsigned element = static_cast<unsigned>((value >> 9) & 1) ? 0x1ff : static_cast<unsigned>(value & 0x1ff);
    const unsigned index = reduce(value, 9) & 1;
    if (dut.get_sum() != reduce(sum, 9) || dut.get_element() != reduce(element, 9) ||
        !dut.get_indexed()[index] || dut.get_indexed()[index ^ 1]) {
      if (passed) {
        std::fprintf(stderr, "signed reductions failed: x8=%u y8=%u sum=%u element=%u indexed=%u,%u\n", x8, y8,
                     static_cast<unsigned>(dut.get_sum()), static_cast<unsigned>(dut.get_element()),
                     static_cast<unsigned>(dut.get_indexed()[0]), static_cast<unsigned>(dut.get_indexed()[1]));
      }
      passed = false;
    }
    if (actual != expected || dut.get_unsigned9() != reduce(value, 9)) {
      if (passed) {
        std::fprintf(stderr,
                     "signed reductions failed: width=%d expected=%u actual=%u "
                     "unsigned9=%u\n",
                     Width, expected, actual, static_cast<unsigned>(dut.get_unsigned9()));
      }
      passed = false;
    }
  };
  if (Width == 9) {
    for (unsigned value = 0; value < 512; ++value) {
      check(value);
    }
  } else {
    check(0);
    check(mask);
    for (unsigned bit = 0; bit < Width; ++bit) {
      check(U(1) << bit);
      check(mask ^ (U(1) << bit));
    }
  }
  return passed;
}

int main() {
  SSignedReductions dut;
  bool passed = true;
#define CHECK_WIDTH(width) \
  passed &= check_width<width>(dut, [&]() { return dut.get_result##width(); });
  CHECK_WIDTH(1);
  CHECK_WIDTH(8);
  CHECK_WIDTH(9);
  CHECK_WIDTH(32);
  CHECK_WIDTH(64);
  CHECK_WIDTH(65);
  CHECK_WIDTH(128);
  CHECK_WIDTH(129);
  CHECK_WIDTH(192);
  CHECK_WIDTH(193);
  CHECK_WIDTH(256);
#undef CHECK_WIDTH
  if (dut.get_constant8() != 6 || dut.get_constant9() != 7) {
    std::fprintf(stderr, "constant reductions failed: constant8=%u constant9=%u\n",
                 static_cast<unsigned>(dut.get_constant8()),
                 static_cast<unsigned>(dut.get_constant9()));
    passed = false;
  }
  if (!passed) return 1;
  std::puts("signed reductions: PASS");
}
