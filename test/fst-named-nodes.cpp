#include <array>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "FstNamedNodes.h"
#include "gsimFst.h"

namespace {

std::string toBinary(uint64_t value, int width) {
  std::string bits(width, '0');
  for (int i = 0; i < width; ++i) {
    if ((value >> i) & 1u) bits[width - 1 - i] = '1';
  }
  return bits;
}

std::string joinWideConst80() {
  // 0x123456789abcdef01234
  return toBinary(UINT64_C(0x1234), 16) + toBinary(UINT64_C(0x56789abcdef01234), 64);
}

struct ExpectedVar {
  const char* name;
  int width;
  fstHandle handle = 0;
  int count = 0;
};

struct Sample {
  uint64_t time;
  std::map<std::string, std::string> values;
};

}  // namespace

int main() {
  constexpr const char* path = "fst-named-nodes.fst";
  std::vector<Sample> samples;
  const std::string wide_const_bits = joinWideConst80();
  {
    SFstNamedNodes dut;
    dut.setWaveformPath(path);
    dut.enableWaveform();

    // Cycle 0: write 0x1234 into _mem[1] via sibling writer _w.
    // Cycle 1: rdwr rw reads _mem[1] (must be 0x1234, NOT overwritten 0xabcd) and writes 0xabcd.
    // Cycle 2: rdwr rw reads _mem[1] (must be 0xabcd) and writes 0x5678.
    struct Stim {
      uint16_t a, b;
      int16_t sa, sb;
      uint8_t wr_en, wr_addr;
      uint16_t wr_data;
      uint8_t rw_en, rw_addr;
      uint16_t rw_wdata;
      uint16_t expected_rw;
    };
    const std::array<Stim, 3> stims = {{
        {0x1234, 0xf00f, 100, 150, 1, 1, 0x1234, 0, 0, 0x0000, 0x0000},
        {0xff00, 0x0101, -50, 25,  0, 0, 0x0000, 1, 1, 0xabcd, 0x1234},
        {0x00aa, 0x0055, -2048, 2047, 0, 0, 0x0000, 1, 1, 0x5678, 0xabcd},
    }};
    uint16_t prev_a = 0;
    for (size_t i = 0; i < stims.size(); ++i) {
      const auto& s = stims[i];
      dut.set_a(s.a);
      dut.set_b(s.b);
      dut.set_sa(static_cast<uint16_t>(s.sa) & 0xfffu);
      dut.set_sb(static_cast<uint16_t>(s.sb) & 0xfffu);
      dut.set_wr_en(s.wr_en);
      dut.set_wr_addr(s.wr_addr);
      dut.set_wr_data(s.wr_data);
      dut.set_rw_en(s.rw_en);
      dut.set_rw_addr(s.rw_addr);
      dut.set_rw_wdata(s.rw_wdata);
      dut.step();
      dut.dump();

      const uint32_t wide = static_cast<uint32_t>(s.a) + static_cast<uint32_t>(s.b);
      const uint16_t xored = static_cast<uint16_t>(s.a ^ s.b);
      const uint16_t chain = static_cast<uint16_t>(xored + 3);
      const uint64_t signed_sub = static_cast<uint64_t>(static_cast<int32_t>(s.sa) - static_cast<int32_t>(s.sb)) & 0x1fffu;
      const uint8_t split_out = static_cast<uint8_t>(((prev_a >> 0) & 0xffu) ^ 37u);
      if (dut.get_narrow_out() != (wide & 0xfu)) {
        std::fprintf(stderr, "cycle %zu narrow_out mismatch\n", i);
        return 1;
      }
      if (dut.get_split_out() != split_out) {
        std::fprintf(stderr, "cycle %zu split_out mismatch: got %u expected %u\n",
                     i, static_cast<unsigned>(dut.get_split_out()), static_cast<unsigned>(split_out));
        return 1;
      }
      if (s.rw_en && dut.get_rw_out() != s.expected_rw) {
        std::fprintf(stderr, "cycle %zu rw_out mismatch: got 0x%04x expected 0x%04x\n",
                     i, static_cast<unsigned>(dut.get_rw_out()), static_cast<unsigned>(s.expected_rw));
        return 1;
      }

      Sample sample;
      sample.time = dut.cycles;
      sample.values = {
          {"alias1", toBinary(xored, 16)},
          {"alias2", toBinary(xored, 16)},
          {"obs_chain", toBinary(chain, 16)},
          {"obs_wide", toBinary(wide, 17)},
          {"obs_const", toBinary(0x5au, 8)},
          {"obs_wide_const", wide_const_bits},
          {"obs_signed", toBinary(signed_sub, 13)},
          {"split_out", toBinary(split_out, 8)},
      };
      if (s.rw_en) {
        sample.values["rw"] = toBinary(s.expected_rw, 16);
        sample.values["rw_out"] = toBinary(s.expected_rw, 16);
      }
      samples.push_back(std::move(sample));
      prev_a = s.a;
    }
  }

  void* reader = fstReaderOpen(path);
  if (!reader) {
    std::fprintf(stderr, "cannot open %s\n", path);
    return 1;
  }

  std::array<ExpectedVar, 10> vars = {{
      {"alias1", 16},
      {"alias2", 16},
      {"obs_chain", 16},
      {"obs_wide", 17},
      {"obs_const", 8},
      {"obs_wide_const", 80},
      {"obs_signed", 13},
      {"split_out", 8},
      {"rw", 16},
      {"rw_out", 16},
  }};
  bool failed = false;
  while (auto* entry = fstReaderIterateHier(reader)) {
    if (entry->htyp != FST_HT_VAR) continue;
    if (std::strncmp(entry->u.var.name, "empty_vec", 9) == 0) {
      std::fprintf(stderr, "unexpected empty_vec FST variable '%s'\n", entry->u.var.name);
      failed = true;
    }
    for (auto& var : vars) {
      if (std::strcmp(entry->u.var.name, var.name) != 0) continue;
      if (entry->u.var.length != static_cast<uint32_t>(var.width)) {
        std::fprintf(stderr, "wrong width for '%s': got %u expected %d\n",
                     var.name, entry->u.var.length, var.width);
        failed = true;
      }
      var.handle = entry->u.var.handle;
      var.count++;
    }
  }
  for (const auto& var : vars) {
    if (var.count != 1) {
      std::fprintf(stderr, "expected 1 declaration for '%s', got %d\n", var.name, var.count);
      failed = true;
    }
  }
  if (failed) {
    fstReaderClose(reader);
    return 1;
  }

  std::vector<char> buffer(128, 0);
  for (const auto& sample : samples) {
    for (const auto& var : vars) {
      auto it = sample.values.find(var.name);
      if (it == sample.values.end()) continue;
      const char* bits = fstReaderGetValueFromHandleAtTime(reader, sample.time, var.handle, buffer.data());
      if (!bits || it->second != bits) {
        std::fprintf(stderr, "FST mismatch for '%s' at time %" PRIu64 ": got '%s' expected '%s'\n",
                     var.name, sample.time, bits ? bits : "(null)", it->second.c_str());
        fstReaderClose(reader);
        return 1;
      }
    }
  }

  fstReaderClose(reader);
  std::puts("fst-named-nodes: PASS");
  return 0;
}
