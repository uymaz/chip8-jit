#include "chip8_jit/interpreters.hpp"
#include "chip8_jit/jit.hpp"
#include "chip8_jit/programs.hpp"
#include "chip8_jit/state.hpp"

#include <cstdint>
#include <cstring>
#include <iostream>
#include <vector>

namespace {

int g_failures = 0;

#define EXPECT_EQ(a, b)                                                                            \
  do {                                                                                             \
    const auto va__ = (a);                                                                         \
    const auto vb__ = (b);                                                                         \
    if (va__ != vb__) {                                                                            \
      std::cerr << "FAIL at " << __FILE__ << ":" << __LINE__ << " — " #a " (" << +va__             \
                << ") != " #b " (" << +vb__ << ")\n";                                              \
      ++g_failures;                                                                                \
    }                                                                                              \
  } while (false)

#define EXPECT_TRUE(cond)                                                                          \
  do {                                                                                             \
    if (!(cond)) {                                                                                 \
      std::cerr << "FAIL at " << __FILE__ << ":" << __LINE__ << " — " #cond " is false\n";         \
      ++g_failures;                                                                                \
    }                                                                                              \
  } while (false)

bool states_equal(const chip8_jit::Chip8State& a, const chip8_jit::Chip8State& b) {
  return std::memcmp(a.v, b.v, sizeof(a.v)) == 0 && a.i == b.i && a.pc == b.pc &&
         std::memcmp(a.stack, b.stack, sizeof(a.stack)) == 0 && a.sp == b.sp &&
         a.delay_timer == b.delay_timer && a.sound_timer == b.sound_timer &&
         a.halted == b.halted && a.rng_state == b.rng_state &&
         a.instructions_executed == b.instructions_executed &&
         std::memcmp(a.display, b.display, sizeof(a.display)) == 0 &&
         std::memcmp(a.ram, b.ram, sizeof(a.ram)) == 0;
}

void test_alu_and_vf_aliasing_parity() {
  chip8_jit::Chip8Asm a;
  // Carry + overflow + borrow + subn + shift + VF-as-Vx aliasing
  a.ld_imm(0, 0xF0u);
  a.ld_imm(1, 0x20u);
  a.add_reg(0, 1); // V0 = 0x10, VF = 1

  a.ld_imm(2, 0x10u);
  a.ld_imm(3, 0x20u);
  a.sub_reg(2, 3); // V2 = 0xF0, VF = 0 (borrow)

  a.ld_imm(4, 0x10u);
  a.ld_imm(5, 0x25u);
  a.subn_reg(4, 5); // V4 = 0x15, VF = 1

  a.ld_imm(15, 0x81u);
  a.shr_reg(15); // Vx == VF: VF ends up holding LSB = 1
  a.ld_imm(6, 0x00u);
  a.ld_reg(6, 15);

  a.ld_imm(15, 0x80u);
  a.shl_reg(15); // Vx == VF: VF ends up holding MSB = 1
  a.ld_imm(7, 0x00u);
  a.ld_reg(7, 15);

  a.ld_imm(15, 0xFFu);
  a.ld_imm(8, 0x05u);
  a.add_reg(15, 8); // Vx == VF: VF ends up holding carry = 1

  a.label("halt");
  a.jmp("halt");

  const auto rom = a.bytes();
  chip8_jit::Chip8State s_sw, s_th, s_jit;
  chip8_jit::load_rom(s_sw, rom);
  chip8_jit::load_rom(s_th, rom);
  chip8_jit::load_rom(s_jit, rom);

  chip8_jit::run_switch(s_sw, 500u);
  chip8_jit::run_threaded(s_th, 500u);
  chip8_jit::BasicBlockJit jit;
  jit.run(s_jit, 500u);

  EXPECT_EQ(s_sw.v[0], 0x10u);
  EXPECT_EQ(s_sw.v[2], 0xF0u);
  EXPECT_EQ(s_sw.v[4], 0x15u);
  EXPECT_EQ(s_sw.v[6], 0x01u);
  EXPECT_EQ(s_sw.v[7], 0x01u);
  EXPECT_EQ(s_sw.v[15], 0x01u);
  EXPECT_TRUE(states_equal(s_sw, s_th));
  EXPECT_TRUE(states_equal(s_sw, s_jit));
}

void test_full_isa_parity() {
  const auto rom = chip8_jit::make_full_isa_rom();
  for (int key_state : {0, 1}) {
    chip8_jit::Chip8State s_sw, s_th, s_jit;
    chip8_jit::load_rom(s_sw, rom);
    chip8_jit::load_rom(s_th, rom);
    chip8_jit::load_rom(s_jit, rom);
    s_sw.keys[1] = static_cast<std::uint8_t>(key_state);
    s_th.keys[1] = static_cast<std::uint8_t>(key_state);
    s_jit.keys[1] = static_cast<std::uint8_t>(key_state);

    // Non-multiple instruction count (12,347) exercises exact tail stopping in BasicBlockJit
    chip8_jit::run_switch(s_sw, 12347u);
    chip8_jit::run_threaded(s_th, 12347u);
    chip8_jit::BasicBlockJit jit;
    jit.run(s_jit, 12347u);

    EXPECT_EQ(s_sw.instructions_executed, 12347u);
    EXPECT_TRUE(states_equal(s_sw, s_th));
    EXPECT_TRUE(states_equal(s_sw, s_jit));
  }
}

void test_self_modifying_code() {
  const auto rom = chip8_jit::make_smc_test_rom();
  chip8_jit::Chip8State s_sw, s_jit;
  chip8_jit::load_rom(s_sw, rom);
  chip8_jit::load_rom(s_jit, rom);

  chip8_jit::run_switch(s_sw, 100u);
  chip8_jit::BasicBlockJit jit;
  jit.run(s_jit, 100u);

  EXPECT_EQ(s_sw.v[1], 0x42u);
  EXPECT_EQ(s_jit.v[1], 0x42u);
  EXPECT_TRUE(jit.invalidations() >= 1u);
  EXPECT_TRUE(states_equal(s_sw, s_jit));
}

void test_x64_emitter_smoke() {
  chip8_jit::Chip8State s;
  chip8_jit::load_rom(s, chip8_jit::make_alu_bench_rom());
  for (bool win64 : {false, true}) {
    std::uint32_t ops = 0;
    bool leaf = true;
    const std::vector<std::uint8_t> code = chip8_jit::emit_block_x64(s, 0x200u, ops, leaf, win64);
    EXPECT_TRUE(!code.empty());
    EXPECT_TRUE(ops > 0u);
    EXPECT_EQ(code.back(), 0xC3u); // RET
  }
}

} // namespace

int main() {
  test_alu_and_vf_aliasing_parity();
  test_full_isa_parity();
  test_self_modifying_code();
  test_x64_emitter_smoke();

  if (g_failures == 0) {
    std::cout << "All chip8_jit tests PASSED.\n";
    return 0;
  }
  std::cerr << g_failures << " test failure(s).\n";
  return 1;
}
