#include <array>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "FstModuleIo.h"
#include "gsimFst.h"

namespace {

std::string toBinary(uint64_t value, int width) {
  std::string bits(width, '0');
  for (int i = 0; i < width; ++i) {
    if ((value >> i) & 1u) bits[width - 1 - i] = '1';
  }
  return bits;
}

std::string joinScope(const std::vector<std::string>& scopes, const char* leaf) {
  std::string full;
  for (const auto& s : scopes) {
    if (!full.empty()) full += '.';
    full += s;
  }
  if (!full.empty()) full += '.';
  full += leaf;
  return full;
}

struct ExpectedVar {
  const char* path;
  int width;
  fstHandle handle = 0;
  int count = 0;
};

struct Sample {
  uint64_t time;
  uint8_t a, b, y;
};

}  // namespace

int main() {
  constexpr const char* path = "fst-module-io.fst";
  std::array<Sample, 3> samples;
  {
    SFstModuleIo dut;
    dut.setWaveformPath(path);
    dut.enableWaveform();
    const std::array<std::pair<uint8_t, uint8_t>, 3> inputs = {{{0x12, 0x34}, {0xaa, 0x55}, {0xff, 0x0f}}};
    for (size_t i = 0; i < inputs.size(); ++i) {
      const uint8_t a = inputs[i].first;
      const uint8_t b = inputs[i].second;
      const uint8_t y = static_cast<uint8_t>(a ^ b);
      dut.set_a(a);
      dut.set_b(b);
      dut.step();
      if (dut.get_y() != y) {
        std::fprintf(stderr, "model mismatch at sample %zu\n", i);
        return 1;
      }
      dut.dump();
      samples[i] = {dut.cycles, a, b, y};
    }
  }

  void* reader = fstReaderOpen(path);
  if (!reader) {
    std::fprintf(stderr, "cannot open %s\n", path);
    return 1;
  }

  std::array<ExpectedVar, 3> vars = {{
      {"gsim.gsim_top.child.in_a", 8},
      {"gsim.gsim_top.child._hidden_in", 8},
      {"gsim.gsim_top.child.out_y", 8},
  }};
  std::vector<std::string> scopes;
  bool failed = false;
  while (auto* entry = fstReaderIterateHier(reader)) {
    if (entry->htyp == FST_HT_SCOPE) {
      scopes.emplace_back(entry->u.scope.name);
      continue;
    }
    if (entry->htyp == FST_HT_UPSCOPE) {
      if (!scopes.empty()) scopes.pop_back();
      continue;
    }
    if (entry->htyp != FST_HT_VAR) continue;
    const std::string full = joinScope(scopes, entry->u.var.name);
    if (std::strcmp(entry->u.var.name, "internal_dead") == 0 ||
        std::strcmp(entry->u.var.name, "alias_internal") == 0) {
      std::fprintf(stderr, "unexpected eliminated L2 signal '%s'\n", full.c_str());
      failed = true;
    }
    for (auto& var : vars) {
      if (full != var.path) continue;
      if (entry->u.var.length != static_cast<uint32_t>(var.width)) {
        std::fprintf(stderr, "wrong width for '%s': got %u expected %d\n",
                     var.path, entry->u.var.length, var.width);
        failed = true;
      }
      var.handle = entry->u.var.handle;
      var.count++;
    }
  }
  for (const auto& var : vars) {
    if (var.count != 1) {
      std::fprintf(stderr, "expected 1 declaration for '%s', got %d\n", var.path, var.count);
      failed = true;
    }
  }
  if (failed) {
    fstReaderClose(reader);
    return 1;
  }

  char buffer[16] = {};
  for (const auto& sample : samples) {
    const std::array<uint8_t, 3> expected = {sample.a, sample.b, sample.y};
    for (size_t i = 0; i < vars.size(); ++i) {
      const char* bits = fstReaderGetValueFromHandleAtTime(reader, sample.time, vars[i].handle, buffer);
      const std::string exp = toBinary(expected[i], vars[i].width);
      if (!bits || exp != bits) {
        std::fprintf(stderr, "FST mismatch for '%s' at time %" PRIu64 ": got '%s' expected '%s'\n",
                     vars[i].path, sample.time, bits ? bits : "(null)", exp.c_str());
        fstReaderClose(reader);
        return 1;
      }
    }
  }

  fstReaderClose(reader);
  std::puts("fst-module-io: PASS");
  return 0;
}
