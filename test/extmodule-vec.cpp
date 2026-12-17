#include <cstdint>
#include <cstdio>

#include "ExtModuleVec.h"

static uint32_t g_ext_bias = 0;

void VecExtImpl(
    uint64_t in1d_0, uint64_t in1d_1,
    uint16_t in2d_0_0, uint16_t in2d_0_1, uint16_t in2d_0_2,
    uint16_t in2d_1_0, uint16_t in2d_1_1, uint16_t in2d_1_2,
    uint64_t& out1d_0, uint64_t& out1d_1,
    uint16_t& out2d_0_0, uint16_t& out2d_0_1, uint16_t& out2d_0_2,
    uint16_t& out2d_1_0, uint16_t& out2d_1_1, uint16_t& out2d_1_2,
    uint8_t bin_0, uint8_t bin_1, uint8_t bin_2,
    uint8_t& bout_0_0, uint8_t& bout_0_1, uint8_t& bout_1_0, uint8_t& bout_1_1,
    uint32_t& scalar_out,
    uint8_t vbun_a_0, uint8_t vbun_a_1,
    uint16_t& vbun_b_0, uint16_t& vbun_b_1) {
  out1d_0 = (in1d_0 * 3ULL) ^ (static_cast<uint64_t>(g_ext_bias) * 0x10001ULL);
  out1d_1 = (in1d_1 * 5ULL) + (static_cast<uint64_t>(g_ext_bias) * 0x20003ULL);

  const uint16_t b16 = static_cast<uint16_t>(g_ext_bias * 7U);
  out2d_0_0 = static_cast<uint16_t>(in2d_0_0 + b16 + 1U);
  out2d_0_1 = static_cast<uint16_t>(in2d_0_1 * 3U + b16 + 2U);
  out2d_0_2 = static_cast<uint16_t>(in2d_0_2 * 5U + b16 + 3U);
  out2d_1_0 = static_cast<uint16_t>(in2d_1_0 * 7U + b16 + 4U);
  out2d_1_1 = static_cast<uint16_t>(in2d_1_1 * 11U + b16 + 5U);
  out2d_1_2 = static_cast<uint16_t>(in2d_1_2 * 13U + b16 + 6U);

  const uint8_t b8 = static_cast<uint8_t>(g_ext_bias * 19U);
  bout_0_0 = static_cast<uint8_t>(bin_0 + b8);
  bout_0_1 = static_cast<uint8_t>(bin_1 * 3U + b8);
  bout_1_0 = static_cast<uint8_t>(bin_2 * 5U + b8);
  bout_1_1 = static_cast<uint8_t>((bin_0 ^ bin_1 ^ bin_2) + b8);

  scalar_out = static_cast<uint32_t>(in2d_0_2) * 257U +
               static_cast<uint32_t>(bin_2) * 17U + g_ext_bias * 0x101U;

  vbun_b_0 = static_cast<uint16_t>(static_cast<uint16_t>(vbun_a_0) * 9U + b16);
  vbun_b_1 = static_cast<uint16_t>(static_cast<uint16_t>(vbun_a_1) * 15U + b16);
}

int main() {
  SExtModuleVec dut;
  g_ext_bias = 0;
  dut.set_reset(1);
  dut.set_in1d_0(0);
  dut.set_in1d_1(0);
  dut.set_base16(0);
  dut.set_base8(0);
  dut.step();
  dut.set_reset(0);

  struct StepCase {
    bool update_inputs;
    uint64_t in0;
    uint64_t in1;
    uint16_t base16;
    uint8_t base8;
    uint32_t bias;
  };

  const StepCase cases[] = {
      // Cycle 0: drive non-trivial inputs across all 1D/2D/Bundle Vec ports.
      {true, 0x1122334455667788ULL, 0x0102030405060708ULL, 0x1230U, 0x20U, 1U},
      // Cycle 1: change all top-level inputs and blackbox bias.
      {true, 0xabcdef0123456789ULL, 0x13579bdf2468ace0ULL, 0x0450U, 0x55U, 2U},
      // Cycle 2: do NOT call any dut.set_*(); only change blackbox state so
      // downstream supernodes wake exclusively via SUPER_EXTMOD activation.
      {false, 0xabcdef0123456789ULL, 0x13579bdf2468ace0ULL, 0x0450U, 0x55U, 5U},
      // Cycle 3: repeat with identical inputs and bias to observe final acc state.
      {false, 0xabcdef0123456789ULL, 0x13579bdf2468ace0ULL, 0x0450U, 0x55U, 5U},
  };

  uint64_t exp_acc = 0;
  for (size_t step_idx = 0; step_idx < sizeof(cases) / sizeof(cases[0]); ++step_idx) {
    const StepCase& tc = cases[step_idx];
    if (tc.update_inputs) {
      dut.set_in1d_0(tc.in0);
      dut.set_in1d_1(tc.in1);
      dut.set_base16(tc.base16);
      dut.set_base8(tc.base8);
    }
    g_ext_bias = tc.bias;
    dut.step();

    const uint16_t in2d_0_0 = static_cast<uint16_t>(tc.base16 + 11U);
    const uint16_t in2d_0_1 = static_cast<uint16_t>(tc.base16 + 23U);
    const uint16_t in2d_0_2 = static_cast<uint16_t>(tc.base16 + 37U);
    const uint16_t in2d_1_0 = static_cast<uint16_t>(tc.base16 + 41U);
    const uint16_t in2d_1_1 = static_cast<uint16_t>(tc.base16 + 53U);
    const uint16_t in2d_1_2 = static_cast<uint16_t>(tc.base16 + 67U);

    const uint8_t bin_0 = static_cast<uint8_t>(tc.base8 + 3U);
    const uint8_t bin_1 = static_cast<uint8_t>(tc.base8 + 7U);
    const uint8_t bin_2 = static_cast<uint8_t>(tc.base8 + 13U);

    const uint8_t vbun_a_0 = static_cast<uint8_t>(tc.base8 + 17U);
    const uint8_t vbun_a_1 = static_cast<uint8_t>(tc.base8 + 29U);

    uint64_t exp_y1d_0 = 0, exp_y1d_1 = 0;
    uint16_t exp_y2d[2][3] = {};
    uint8_t exp_ybout[2][2] = {};
    uint32_t exp_yscalar = 0;
    uint16_t exp_yvbun_0 = 0, exp_yvbun_1 = 0;

    VecExtImpl(tc.in0, tc.in1,
               in2d_0_0, in2d_0_1, in2d_0_2,
               in2d_1_0, in2d_1_1, in2d_1_2,
               exp_y1d_0, exp_y1d_1,
               exp_y2d[0][0], exp_y2d[0][1], exp_y2d[0][2],
               exp_y2d[1][0], exp_y2d[1][1], exp_y2d[1][2],
               bin_0, bin_1, bin_2,
               exp_ybout[0][0], exp_ybout[0][1], exp_ybout[1][0], exp_ybout[1][1],
               exp_yscalar,
               vbun_a_0, vbun_a_1,
               exp_yvbun_0, exp_yvbun_1);

    if (dut.get_y1d_0() != exp_y1d_0 || dut.get_y1d_1() != exp_y1d_1) {
      std::fprintf(stderr, "extmodule-vec y1d mismatch at step %zu\n", step_idx);
      return 1;
    }
    if (dut.get_y2d_0_0() != exp_y2d[0][0] || dut.get_y2d_0_1() != exp_y2d[0][1] ||
        dut.get_y2d_0_2() != exp_y2d[0][2] || dut.get_y2d_1_0() != exp_y2d[1][0] ||
        dut.get_y2d_1_1() != exp_y2d[1][1] || dut.get_y2d_1_2() != exp_y2d[1][2]) {
      std::fprintf(stderr, "extmodule-vec y2d mismatch at step %zu\n", step_idx);
      return 1;
    }
    if (dut.get_ybout_0_0() != exp_ybout[0][0] || dut.get_ybout_0_1() != exp_ybout[0][1] ||
        dut.get_ybout_1_0() != exp_ybout[1][0] || dut.get_ybout_1_1() != exp_ybout[1][1]) {
      std::fprintf(stderr, "extmodule-vec ybout mismatch at step %zu\n", step_idx);
      return 1;
    }
    if (dut.get_yscalar() != exp_yscalar) {
      std::fprintf(stderr, "extmodule-vec yscalar mismatch at step %zu\n", step_idx);
      return 1;
    }
    if (dut.get_yvbun_0() != exp_yvbun_0 || dut.get_yvbun_1() != exp_yvbun_1) {
      std::fprintf(stderr, "extmodule-vec yvbun mismatch at step %zu\n", step_idx);
      return 1;
    }
    if (dut.get_acc_out() != exp_acc) {
      std::fprintf(stderr, "extmodule-vec acc mismatch at step %zu: exp=0x%llx act=0x%llx\n",
                   step_idx,
                   static_cast<unsigned long long>(exp_acc),
                   static_cast<unsigned long long>(dut.get_acc_out()));
      return 1;
    }
    exp_acc += (exp_y1d_0 ^ exp_y1d_1);
  }

  std::puts("extmodule vec: PASS");
  return 0;
}
