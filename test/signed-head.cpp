#include "SignedHead.h"
#include <cstdio>

int main() {
  SSignedHead dut;
  unsigned mismatches = 0;
  for (unsigned value = 0; value < 65536; ++value) {
    dut.set_value(value);
    dut.step();
    const unsigned expected = value >> 8;
    const unsigned actual = dut.get_result();
    if (actual != expected) {
      if (mismatches == 0) {
        std::fprintf(stderr, "signed head failed: value=%04x expected=%02x actual=%02x\n",
                     value, expected, actual);
      }
      ++mismatches;
    }
  }
  if (mismatches != 0) {
    std::fprintf(stderr, "signed head: %u/65536 mismatches\n", mismatches);
    return 1;
  }
  std::puts("signed head: PASS (65536 inputs)");
}
