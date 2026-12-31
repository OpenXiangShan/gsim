#include <bitset>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "FstWideCat.h"
#include "gsimFst.h"

int main() {
  constexpr const char* path = "fst-wide-cat.fst";
  constexpr int width = 514 * 64;
  std::string expected[2];
  {
    SFstWideCat dut;
    dut.setWaveformPath(path);
    dut.enableWaveform();
    for (int i = 0; i < 2; ++i) {
      uint64_t a = 0x8123456789abcdefULL + i;
      uint64_t b = 0xfedcba9876543210ULL - i;
      uint64_t c = 0x55aa55aa55aa55aaULL ^ i;
      dut.set_a(a);
      dut.set_b(b);
      dut.set_c(c);
      dut.step();
      if (dut.get_top() != c || dut.get_bottom() != a) return 1;
      dut.dump(i + 1);

      auto bits = [](uint64_t word) { return std::bitset<64>(word).to_string(); };
      expected[i] = bits(c);
      for (int line = 0; line < 64; ++line) {
        for (uint64_t word : {a, b, c, b, a, c, a, b}) expected[i] += bits(word);
      }
      expected[i] += bits(a);
    }
  }

  void* reader = fstReaderOpen(path);
  if (!reader) return 2;
  fstHandle handle = 0;
  while (auto* entry = fstReaderIterateHier(reader)) {
    if (entry->htyp == FST_HT_VAR && !std::strcmp(entry->u.var.name, "bus") &&
        entry->u.var.length == width) handle = entry->u.var.handle;
  }
  bool passed = handle != 0;
  std::string buffer(width + 1, '\0');
  for (int i = 0; passed && i < 2; ++i) {
    const char* value = fstReaderGetValueFromHandleAtTime(reader, i + 1, handle, buffer.data());
    passed = value && expected[i] == value;
  }
  fstReaderClose(reader);
  if (!passed) return 3;
  std::puts("wide split cat waveform: PASS");
  return 0;
}
