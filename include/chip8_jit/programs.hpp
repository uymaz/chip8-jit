#pragma once

#include "chip8_jit/state.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace chip8_jit {

class Chip8Asm {
public:
  std::uint16_t pc() const noexcept { return static_cast<std::uint16_t>(kProgramStart + code_.size()); }

  void label(const std::string& name) {
    const std::uint16_t addr = pc();
    labels_[name] = addr;
    auto it = fixups_.find(name);
    if (it != fixups_.end()) {
      for (std::size_t off : it->second) {
        const std::uint16_t hi_nibble = static_cast<std::uint16_t>(code_[off] & 0xF0u);
        code_[off] = static_cast<std::uint8_t>(hi_nibble | ((addr >> 8) & 0x0Fu));
        code_[off + 1] = static_cast<std::uint8_t>(addr & 0xFFu);
      }
      fixups_.erase(it);
    }
  }

  void emit16(std::uint16_t op) {
    code_.push_back(static_cast<std::uint8_t>(op >> 8));
    code_.push_back(static_cast<std::uint8_t>(op & 0xFFu));
  }

  void emit12_label(std::uint8_t top_nibble, const std::string& lbl) {
    auto it = labels_.find(lbl);
    if (it != labels_.end()) {
      emit16(static_cast<std::uint16_t>((static_cast<std::uint16_t>(top_nibble) << 12) | (it->second & 0x0FFFu)));
    } else {
      fixups_[lbl].push_back(code_.size());
      emit16(static_cast<std::uint16_t>(static_cast<std::uint16_t>(top_nibble) << 12));
    }
  }

  void cls() { emit16(0x00E0u); }
  void ret() { emit16(0x00EEu); }
  void jmp(const std::string& lbl) { emit12_label(0x1u, lbl); }
  void jmp(std::uint16_t addr) { emit16(static_cast<std::uint16_t>(0x1000u | (addr & 0x0FFFu))); }
  void call(const std::string& lbl) { emit12_label(0x2u, lbl); }
  void se_imm(std::uint8_t x, std::uint8_t kk) { emit16(static_cast<std::uint16_t>(0x3000u | (x << 8) | kk)); }
  void sne_imm(std::uint8_t x, std::uint8_t kk) { emit16(static_cast<std::uint16_t>(0x4000u | (x << 8) | kk)); }
  void se_reg(std::uint8_t x, std::uint8_t y) { emit16(static_cast<std::uint16_t>(0x5000u | (x << 8) | (y << 4))); }
  void ld_imm(std::uint8_t x, std::uint8_t kk) { emit16(static_cast<std::uint16_t>(0x6000u | (x << 8) | kk)); }
  void add_imm(std::uint8_t x, std::uint8_t kk) { emit16(static_cast<std::uint16_t>(0x7000u | (x << 8) | kk)); }
  void ld_reg(std::uint8_t x, std::uint8_t y) { emit16(static_cast<std::uint16_t>(0x8000u | (x << 8) | (y << 4))); }
  void or_reg(std::uint8_t x, std::uint8_t y) { emit16(static_cast<std::uint16_t>(0x8001u | (x << 8) | (y << 4))); }
  void and_reg(std::uint8_t x, std::uint8_t y) { emit16(static_cast<std::uint16_t>(0x8002u | (x << 8) | (y << 4))); }
  void xor_reg(std::uint8_t x, std::uint8_t y) { emit16(static_cast<std::uint16_t>(0x8003u | (x << 8) | (y << 4))); }
  void add_reg(std::uint8_t x, std::uint8_t y) { emit16(static_cast<std::uint16_t>(0x8004u | (x << 8) | (y << 4))); }
  void sub_reg(std::uint8_t x, std::uint8_t y) { emit16(static_cast<std::uint16_t>(0x8005u | (x << 8) | (y << 4))); }
  void shr_reg(std::uint8_t x, std::uint8_t y = 0) { emit16(static_cast<std::uint16_t>(0x8006u | (x << 8) | (y << 4))); }
  void subn_reg(std::uint8_t x, std::uint8_t y) { emit16(static_cast<std::uint16_t>(0x8007u | (x << 8) | (y << 4))); }
  void shl_reg(std::uint8_t x, std::uint8_t y = 0) { emit16(static_cast<std::uint16_t>(0x800Eu | (x << 8) | (y << 4))); }
  void sne_reg(std::uint8_t x, std::uint8_t y) { emit16(static_cast<std::uint16_t>(0x9000u | (x << 8) | (y << 4))); }
  void ldi(std::uint16_t addr) { emit16(static_cast<std::uint16_t>(0xA000u | (addr & 0x0FFFu))); }
  void ldi(const std::string& lbl) { emit12_label(0xAu, lbl); }
  void jmp_v0(std::uint16_t addr) { emit16(static_cast<std::uint16_t>(0xB000u | (addr & 0x0FFFu))); }
  void rnd(std::uint8_t x, std::uint8_t kk) { emit16(static_cast<std::uint16_t>(0xC000u | (x << 8) | kk)); }
  void drw(std::uint8_t x, std::uint8_t y, std::uint8_t n) { emit16(static_cast<std::uint16_t>(0xD000u | (x << 8) | (y << 4) | (n & 0x0Fu))); }
  void skp(std::uint8_t x) { emit16(static_cast<std::uint16_t>(0xE09Eu | (x << 8))); }
  void sknp(std::uint8_t x) { emit16(static_cast<std::uint16_t>(0xE0A1u | (x << 8))); }
  void ld_dt(std::uint8_t x) { emit16(static_cast<std::uint16_t>(0xF007u | (x << 8))); }
  void ld_key(std::uint8_t x) { emit16(static_cast<std::uint16_t>(0xF00Au | (x << 8))); }
  void set_dt(std::uint8_t x) { emit16(static_cast<std::uint16_t>(0xF015u | (x << 8))); }
  void set_st(std::uint8_t x) { emit16(static_cast<std::uint16_t>(0xF018u | (x << 8))); }
  void add_i(std::uint8_t x) { emit16(static_cast<std::uint16_t>(0xF01Eu | (x << 8))); }
  void font_i(std::uint8_t x) { emit16(static_cast<std::uint16_t>(0xF029u | (x << 8))); }
  void bcd(std::uint8_t x) { emit16(static_cast<std::uint16_t>(0xF033u | (x << 8))); }
  void dump(std::uint8_t x) { emit16(static_cast<std::uint16_t>(0xF055u | (x << 8))); }
  void load(std::uint8_t x) { emit16(static_cast<std::uint16_t>(0xF065u | (x << 8))); }

  const std::vector<std::uint8_t>& bytes() const noexcept { return code_; }

private:
  std::vector<std::uint8_t> code_;
  std::unordered_map<std::string, std::uint16_t> labels_;
  std::unordered_map<std::string, std::vector<std::size_t>> fixups_;
};

// Pure compute-heavy ALU/branch/call benchmark ROM (never halts).
inline std::vector<std::uint8_t> make_alu_bench_rom() {
  Chip8Asm a;
  a.ld_imm(0, 0x13u);
  a.ld_imm(1, 0x29u);
  a.ld_imm(2, 0xA5u);
  a.ld_imm(3, 0x5Au);
  a.ld_imm(4, 0x01u);
  a.ldi(0x0400u);

  a.label("loop");
  a.ld_imm(5, 16u);
  a.label("inner");
  a.add_reg(0, 1);
  a.xor_reg(1, 2);
  a.sub_reg(2, 3);
  a.add_imm(3, 7u);
  a.shl_reg(4);
  a.sne_imm(4, 0x00u);
  a.ld_imm(4, 0x01u);
  a.shr_reg(1);
  a.or_reg(0, 4);
  a.and_reg(2, 0);
  a.add_i(4);
  a.call("mix_fn");
  a.add_imm(5, 0xFFu); // V5--
  a.se_imm(5, 0x00u);
  a.jmp("inner");
  a.jmp("loop");

  a.label("mix_fn");
  a.subn_reg(1, 0);
  a.add_imm(0, 0x11u);
  a.ret();

  return a.bytes();
}

// Exercises all 35 CHIP-8 instructions including RND, DRW collision, BCD, font, dump/load, key skips.
inline std::vector<std::uint8_t> make_full_isa_rom() {
  Chip8Asm a;
  a.cls();
  a.ld_imm(0, 0x55u);
  a.ld_imm(1, 0x0Au);
  a.set_dt(0);
  a.set_st(1);
  a.ld_dt(2);
  a.ld_imm(3, 0x00u);

  a.label("loop");
  a.rnd(4, 0x0Fu);
  a.font_i(4);
  a.ld_imm(5, 8u);
  a.ld_imm(6, 8u);
  a.drw(5, 6, 5u);
  // Draw overlapping sprite at same coords to test VF collision
  a.drw(5, 6, 5u);
  a.add_reg(3, 15u);

  // BCD + RAM roundtrip at $0500
  a.ld_imm(7, 237u);
  a.ldi(0x0500u);
  a.bcd(7);
  a.load(2);
  a.add_reg(0, 1);
  a.xor_reg(0, 2);

  // Key skips (keys[1] = 1 in test or 0 in bench)
  a.ld_imm(8, 1u);
  a.skp(8);
  a.add_imm(3, 1u);
  a.sknp(8);
  a.add_imm(3, 2u);

  // Indirect jump V0 + offset
  a.ld_imm(0, 0x02u);
  a.jmp_v0(static_cast<std::uint16_t>(a.pc() + 2u)); // skips next 2 bytes if V0==2 (always true)
  a.ld_imm(9, 0xFFu);                                // skipped!
  a.ld_imm(9, 0x42u);

  // Subroutine + arithmetic + VF aliasing test
  a.call("sub_work");
  a.add_imm(10, 1u);
  a.se_imm(10, 20u);
  a.jmp("loop");
  a.cls();
  a.jmp("loop");

  a.label("sub_work");
  a.ld_imm(15, 0x81u);
  a.shr_reg(15); // Vx == VF quirk
  a.add_reg(9, 15);
  a.shl_reg(15);
  a.sub_reg(9, 15);
  a.ret();

  return a.bytes();
}

// Self-modifying code test: executes patch_site (so JIT compiles it), overwrites it via Fx55,
// and jumps back to verify cache invalidation & recompilation.
inline std::vector<std::uint8_t> make_smc_test_rom() {
  Chip8Asm a;
  a.ld_imm(2, 0x00u);
  a.label("patch_site");
  a.ld_imm(1, 0x11u); // initially 0x6111; patched to 0x6142 on pass 1!
  a.add_imm(2, 0x01u);
  a.se_imm(2, 0x01u);
  a.jmp("done");
  // First pass: overwrite already-compiled patch_site with 0x6142 and jump back
  a.ld_imm(0, 0x61u);
  a.ld_imm(1, 0x42u);
  a.ldi("patch_site");
  a.dump(1);
  a.jmp("patch_site");
  a.label("done");
  a.jmp("done");
  return a.bytes();
}

} // namespace chip8_jit
