#include "chip8_jit/jit.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace chip8_jit {

namespace {

// Compact x86-64 emitter supporting both Win64 (RCX, shadow space) and SysV AMD64 (RDI) ABIs.
class X64Asm {
public:
  void emit8(std::uint8_t b) { buf_.push_back(b); }
  void emit16(std::uint16_t w) {
    emit8(static_cast<std::uint8_t>(w & 0xFFu));
    emit8(static_cast<std::uint8_t>((w >> 8) & 0xFFu));
  }
  void emit32(std::uint32_t d) {
    emit8(static_cast<std::uint8_t>(d & 0xFFu));
    emit8(static_cast<std::uint8_t>((d >> 8) & 0xFFu));
    emit8(static_cast<std::uint8_t>((d >> 16) & 0xFFu));
    emit8(static_cast<std::uint8_t>((d >> 24) & 0xFFu));
  }
  void emit64(std::uint64_t q) {
    emit32(static_cast<std::uint32_t>(q & 0xFFFFFFFFu));
    emit32(static_cast<std::uint32_t>(q >> 32));
  }

  // Register indices: RAX=0, RCX=1, RDX=2, RBX=3, RSP=4, RBP=5, RSI=6, RDI=7, R8=8..R11=11
  void rex(bool w, int reg, int rm) {
    const std::uint8_t r = static_cast<std::uint8_t>(
        0x40u | (w ? 0x08u : 0u) | ((reg & 8) ? 0x04u : 0u) | ((rm & 8) ? 0x01u : 0u));
    if (r != 0x40u) emit8(r);
  }

  void rex_always(bool w, int reg, int rm) {
    emit8(static_cast<std::uint8_t>(
        0x40u | (w ? 0x08u : 0u) | ((reg & 8) ? 0x04u : 0u) | ((rm & 8) ? 0x01u : 0u)));
  }

  void modrm_disp32(int reg, int base, std::int32_t disp) {
    emit8(static_cast<std::uint8_t>(0x80u | ((reg & 7) << 3) | (base & 7)));
    if ((base & 7) == 4) emit8(0x24u);
    emit32(static_cast<std::uint32_t>(disp));
  }

  void modrm_reg(int reg, int rm) {
    emit8(static_cast<std::uint8_t>(0xC0u | ((reg & 7) << 3) | (rm & 7)));
  }

  void push_r64(int reg) {
    if (reg & 8) emit8(0x41u);
    emit8(static_cast<std::uint8_t>(0x50u + (reg & 7)));
  }

  void pop_r64(int reg) {
    if (reg & 8) emit8(0x41u);
    emit8(static_cast<std::uint8_t>(0x58u + (reg & 7)));
  }

  void sub_rsp_imm8(std::int8_t imm) {
    emit8(0x48u); emit8(0x83u); emit8(0xECu); emit8(static_cast<std::uint8_t>(imm));
  }

  void add_rsp_imm8(std::int8_t imm) {
    emit8(0x48u); emit8(0x83u); emit8(0xC4u); emit8(static_cast<std::uint8_t>(imm));
  }

  void mov_r64_r64(int dst, int src) {
    rex(true, src, dst);
    emit8(0x89u);
    modrm_reg(src, dst);
  }

  void mov_r64_imm64(int dst, std::uint64_t val) {
    rex_always(true, 0, dst);
    emit8(static_cast<std::uint8_t>(0xB8u + (dst & 7)));
    emit64(val);
  }

  void mov_r32_imm32(int dst, std::uint32_t val) {
    rex(false, 0, dst);
    emit8(static_cast<std::uint8_t>(0xB8u + (dst & 7)));
    emit32(val);
  }

  void movzx_r32_m8(int dst, int base, std::int32_t disp) {
    rex(false, dst, base);
    emit8(0x0Fu); emit8(0xB6u);
    modrm_disp32(dst, base, disp);
  }

  void movzx_r32_m16(int dst, int base, std::int32_t disp) {
    rex(false, dst, base);
    emit8(0x0Fu); emit8(0xB7u);
    modrm_disp32(dst, base, disp);
  }

  void mov_m8_r8(int base, std::int32_t disp, int src) {
    // Use 0x40 REX prefix if src >= 4 (so SPL/BPL/SIL/DIL or R8B..R11B encode properly).
    if ((src >= 4) || (base & 8)) {
      rex_always(false, src, base);
    }
    emit8(0x88u);
    modrm_disp32(src, base, disp);
  }

  void mov_m8_imm8(int base, std::int32_t disp, std::uint8_t imm) {
    rex(false, 0, base);
    emit8(0xC6u);
    modrm_disp32(0, base, disp);
    emit8(imm);
  }

  void mov_m16_r16(int base, std::int32_t disp, int src) {
    emit8(0x66u);
    rex(false, src, base);
    emit8(0x89u);
    modrm_disp32(src, base, disp);
  }

  void mov_m16_imm16(int base, std::int32_t disp, std::uint16_t imm) {
    emit8(0x66u);
    rex(false, 0, base);
    emit8(0xC7u);
    modrm_disp32(0, base, disp);
    emit16(imm);
  }

  void add_r32_r32(int dst, int src) { rex(false, src, dst); emit8(0x01u); modrm_reg(src, dst); }
  void sub_r32_r32(int dst, int src) { rex(false, src, dst); emit8(0x29u); modrm_reg(src, dst); }
  void and_r32_r32(int dst, int src) { rex(false, src, dst); emit8(0x21u); modrm_reg(src, dst); }
  void or_r32_r32(int dst, int src)  { rex(false, src, dst); emit8(0x09u); modrm_reg(src, dst); }
  void xor_r32_r32(int dst, int src) { rex(false, src, dst); emit8(0x31u); modrm_reg(src, dst); }
  void cmp_r32_r32(int a, int b)     { rex(false, b, a);   emit8(0x39u); modrm_reg(b, a); }

  void add_r32_imm32(int dst, std::uint32_t imm) {
    rex(false, 0, dst); emit8(0x81u); modrm_reg(0, dst); emit32(imm);
  }
  void and_r32_imm32(int dst, std::uint32_t imm) {
    rex(false, 0, dst); emit8(0x81u); modrm_reg(4, dst); emit32(imm);
  }
  void cmp_r32_imm32(int dst, std::uint32_t imm) {
    rex(false, 0, dst); emit8(0x81u); modrm_reg(7, dst); emit32(imm);
  }

  void shr_r32_imm8(int dst, std::uint8_t sh) {
    rex(false, 0, dst); emit8(0xC1u); modrm_reg(5, dst); emit8(sh);
  }
  void shl_r32_imm8(int dst, std::uint8_t sh) {
    rex(false, 0, dst); emit8(0xC1u); modrm_reg(4, dst); emit8(sh);
  }

  // CMOVcc r32, r32 (cc: 0x44=E, 0x45=NE)
  void cmov_r32_r32(std::uint8_t cc_opcode, int dst, int src) {
    rex(false, dst, src);
    emit8(0x0Fu); emit8(cc_opcode);
    modrm_reg(dst, src);
  }

  // SETAE r8 (cc=0x93)
  void setae_r8(int dst) {
    if (dst >= 4) rex_always(false, 0, dst);
    emit8(0x0Fu); emit8(0x93u); modrm_reg(0, dst);
  }

  // Store RAX (16-bit) at [base + disp + rcx*2]
  void mov_m16_sib(int base, std::int32_t disp, int idx_reg, int src) {
    emit8(0x66u);
    // SIB index uses X bit (0x02) in REX
    const std::uint8_t r = static_cast<std::uint8_t>(
        0x40u | ((src & 8) ? 0x04u : 0u) | ((idx_reg & 8) ? 0x02u : 0u) | ((base & 8) ? 0x01u : 0u));
    if (r != 0x40u) emit8(r);
    emit8(0x89u);
    emit8(static_cast<std::uint8_t>(0x84u | ((src & 7) << 3)));
    emit8(static_cast<std::uint8_t>(0x40u | ((idx_reg & 7) << 3) | (base & 7))); // scale=2
    emit32(static_cast<std::uint32_t>(disp));
  }

  void movzx_m16_sib(int dst, int base, std::int32_t disp, int idx_reg) {
    const std::uint8_t r = static_cast<std::uint8_t>(
        0x40u | ((dst & 8) ? 0x04u : 0u) | ((idx_reg & 8) ? 0x02u : 0u) | ((base & 8) ? 0x01u : 0u));
    if (r != 0x40u) emit8(r);
    emit8(0x0Fu); emit8(0xB7u);
    emit8(static_cast<std::uint8_t>(0x84u | ((dst & 7) << 3)));
    emit8(static_cast<std::uint8_t>(0x40u | ((idx_reg & 7) << 3) | (base & 7)));
    emit32(static_cast<std::uint32_t>(disp));
  }

  void call_rax() { emit8(0xFFu); emit8(0xD0u); }
  void ret() { emit8(0xC3u); }

  const std::vector<std::uint8_t>& bytes() const noexcept { return buf_; }

private:
  std::vector<std::uint8_t> buf_;
};

bool needs_helper_x64(std::uint16_t op) noexcept {
  const std::uint8_t top = static_cast<std::uint8_t>(op >> 12);
  const std::uint8_t kk = static_cast<std::uint8_t>(op & 0xFFu);
  if (top == 0x0u && op != 0x00EEu) return true;
  if (top == 0xCu || top == 0xDu || top == 0xEu) return true;
  if (top == 0xFu && kk != 0x07u && kk != 0x15u && kk != 0x18u && kk != 0x1Eu) return true;
  return false;
}

} // namespace

std::vector<std::uint8_t> emit_block_x64(const Chip8State& state,
                                         std::uint16_t start_pc,
                                         std::uint32_t& out_ops,
                                         bool& out_is_leaf,
                                         bool win64_abi) {
  constexpr std::uint32_t kMaxBlockOps = 32u;

  bool is_leaf = true;
  std::uint16_t scan_pc = start_pc;
  std::uint32_t scan_ops = 0;
  while (scan_ops < kMaxBlockOps) {
    const std::uint16_t op = static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(state.ram[scan_pc & 0x0FFFu]) << 8) |
        state.ram[(scan_pc + 1u) & 0x0FFFu]);
    ++scan_ops;
    const std::uint8_t top = static_cast<std::uint8_t>(op >> 12);
    if (needs_helper_x64(op)) is_leaf = false;
    scan_pc = static_cast<std::uint16_t>((scan_pc + 2u) & 0x0FFFu);
    const std::uint8_t kk = static_cast<std::uint8_t>(op & 0xFFu);
    if (op == 0x00EEu || top == 0x1u || top == 0x2u || top == 0x3u || top == 0x4u ||
        top == 0x5u || top == 0x9u || top == 0xBu || top == 0xEu ||
        (top == 0x0u && op != 0x00EEu) || (top == 0xFu && (kk == 0x0Au || kk == 0x55u || kk == 0x33u))) {
      break;
    }
  }

  constexpr int kRAX = 0, kRCX = 1, kRDX = 2, kRBX = 3, kRSI = 6, kRDI = 7, kR8 = 8, kR9 = 9, kR10 = 10, kR11 = 11;
  const int arg0_reg = win64_abi ? kRCX : kRDI;
  const int state_reg = is_leaf ? kR11 : kRBX;

  X64Asm a;
  if (!is_leaf) {
    a.push_r64(kRBX);
    if (win64_abi) a.sub_rsp_imm8(32);
  }
  a.mov_r64_r64(state_reg, arg0_reg);

  constexpr std::int32_t kOffI = static_cast<std::int32_t>(offsetof(Chip8State, i));
  constexpr std::int32_t kOffPc = static_cast<std::int32_t>(offsetof(Chip8State, pc));
  constexpr std::int32_t kOffStack = static_cast<std::int32_t>(offsetof(Chip8State, stack));
  constexpr std::int32_t kOffSp = static_cast<std::int32_t>(offsetof(Chip8State, sp));
  constexpr std::int32_t kOffDt = static_cast<std::int32_t>(offsetof(Chip8State, delay_timer));
  constexpr std::int32_t kOffSt = static_cast<std::int32_t>(offsetof(Chip8State, sound_timer));

  std::uint16_t cur_pc = start_pc;
  std::uint32_t ops = 0;
  bool pc_written = false;

  while (ops < kMaxBlockOps) {
    const std::uint16_t op = static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(state.ram[cur_pc & 0x0FFFu]) << 8) |
        state.ram[(cur_pc + 1u) & 0x0FFFu]);
    const std::uint16_t next_pc = static_cast<std::uint16_t>((cur_pc + 2u) & 0x0FFFu);
    ++ops;
    cur_pc = next_pc;

    const std::uint8_t top = static_cast<std::uint8_t>(op >> 12);
    const std::uint8_t x = static_cast<std::uint8_t>((op >> 8) & 0x0Fu);
    const std::uint8_t y = static_cast<std::uint8_t>((op >> 4) & 0x0Fu);
    const std::uint8_t kk = static_cast<std::uint8_t>(op & 0xFFu);
    const std::uint16_t nnn = static_cast<std::uint16_t>(op & 0x0FFFu);

    if (op == 0x00EEu) {
      a.movzx_r32_m8(kRAX, state_reg, kOffSp);
      a.add_r32_imm32(kRAX, 0xFFFFFFFFu);
      a.and_r32_imm32(kRAX, 0x0Fu);
      a.mov_m8_r8(state_reg, kOffSp, kRAX);
      a.movzx_m16_sib(kRDX, state_reg, kOffStack, kRAX);
      a.mov_m16_r16(state_reg, kOffPc, kRDX);
      pc_written = true;
      break;
    }

    if (top == 0x1u) {
      a.mov_m16_imm16(state_reg, kOffPc, nnn);
      pc_written = true;
      break;
    }

    if (top == 0x2u) {
      a.movzx_r32_m8(kRAX, state_reg, kOffSp);
      a.and_r32_imm32(kRAX, 0x0Fu);
      a.mov_r32_imm32(kRDX, next_pc);
      a.mov_m16_sib(state_reg, kOffStack, kRAX, kRDX);
      a.add_r32_imm32(kRAX, 1u);
      a.and_r32_imm32(kRAX, 0x0Fu);
      a.mov_m8_r8(state_reg, kOffSp, kRAX);
      a.mov_m16_imm16(state_reg, kOffPc, nnn);
      pc_written = true;
      break;
    }

    if (top == 0x3u || top == 0x4u) {
      const std::uint16_t skip_pc = static_cast<std::uint16_t>((next_pc + 2u) & 0x0FFFu);
      a.movzx_r32_m8(kRAX, state_reg, x);
      a.cmp_r32_imm32(kRAX, kk);
      a.mov_r32_imm32(kR8, next_pc);
      a.mov_r32_imm32(kR9, skip_pc);
      a.cmov_r32_r32((top == 0x3u) ? 0x44u : 0x45u, kR8, kR9);
      a.mov_m16_r16(state_reg, kOffPc, kR8);
      pc_written = true;
      break;
    }

    if (top == 0x5u || top == 0x9u) {
      const std::uint16_t skip_pc = static_cast<std::uint16_t>((next_pc + 2u) & 0x0FFFu);
      a.movzx_r32_m8(kRAX, state_reg, x);
      a.movzx_r32_m8(kRDX, state_reg, y);
      a.cmp_r32_r32(kRAX, kRDX);
      a.mov_r32_imm32(kR8, next_pc);
      a.mov_r32_imm32(kR9, skip_pc);
      a.cmov_r32_r32((top == 0x5u) ? 0x44u : 0x45u, kR8, kR9);
      a.mov_m16_r16(state_reg, kOffPc, kR8);
      pc_written = true;
      break;
    }

    if (top == 0x6u) {
      a.mov_m8_imm8(state_reg, x, kk);
      continue;
    }

    if (top == 0x7u) {
      a.movzx_r32_m8(kRAX, state_reg, x);
      a.add_r32_imm32(kRAX, kk);
      a.mov_m8_r8(state_reg, x, kRAX);
      continue;
    }

    if (top == 0x8u) {
      const std::uint8_t sub = static_cast<std::uint8_t>(op & 0x0Fu);
      a.movzx_r32_m8(kRAX, state_reg, x);
      a.movzx_r32_m8(kRDX, state_reg, y);
      switch (sub) {
        case 0x0u: a.mov_m8_r8(state_reg, x, kRDX); break;
        case 0x1u: a.or_r32_r32(kRAX, kRDX); a.mov_m8_r8(state_reg, x, kRAX); break;
        case 0x2u: a.and_r32_r32(kRAX, kRDX); a.mov_m8_r8(state_reg, x, kRAX); break;
        case 0x3u: a.xor_r32_r32(kRAX, kRDX); a.mov_m8_r8(state_reg, x, kRAX); break;
        case 0x4u:
          a.add_r32_r32(kRAX, kRDX);
          a.mov_m8_r8(state_reg, x, kRAX);
          a.shr_r32_imm8(kRAX, 8u);
          a.mov_m8_r8(state_reg, 15, kRAX);
          break;
        case 0x5u:
          a.mov_r32_imm32(kR8, 0u);
          a.cmp_r32_r32(kRAX, kRDX);
          a.setae_r8(kR8);
          a.sub_r32_r32(kRAX, kRDX);
          a.mov_m8_r8(state_reg, x, kRAX);
          a.mov_m8_r8(state_reg, 15, kR8);
          break;
        case 0x6u:
          a.mov_r64_r64(kR8, kRAX);
          a.and_r32_imm32(kR8, 1u);
          a.shr_r32_imm8(kRAX, 1u);
          a.mov_m8_r8(state_reg, x, kRAX);
          a.mov_m8_r8(state_reg, 15, kR8);
          break;
        case 0x7u:
          a.mov_r32_imm32(kR8, 0u);
          a.cmp_r32_r32(kRDX, kRAX);
          a.setae_r8(kR8);
          a.sub_r32_r32(kRDX, kRAX);
          a.mov_m8_r8(state_reg, x, kRDX);
          a.mov_m8_r8(state_reg, 15, kR8);
          break;
        case 0xEu:
          a.mov_r64_r64(kR8, kRAX);
          a.shr_r32_imm8(kR8, 7u);
          a.shl_r32_imm8(kRAX, 1u);
          a.mov_m8_r8(state_reg, x, kRAX);
          a.mov_m8_r8(state_reg, 15, kR8);
          break;
        default: break;
      }
      continue;
    }

    if (top == 0xAu) {
      a.mov_m16_imm16(state_reg, kOffI, nnn);
      continue;
    }

    if (top == 0xBu) {
      a.movzx_r32_m8(kRAX, state_reg, 0);
      a.add_r32_imm32(kRAX, nnn);
      a.and_r32_imm32(kRAX, 0x0FFFu);
      a.mov_m16_r16(state_reg, kOffPc, kRAX);
      pc_written = true;
      break;
    }

    if (top == 0xFu && kk == 0x07u) {
      a.movzx_r32_m8(kRAX, state_reg, kOffDt);
      a.mov_m8_r8(state_reg, x, kRAX);
      continue;
    }
    if (top == 0xFu && kk == 0x15u) {
      a.movzx_r32_m8(kRAX, state_reg, x);
      a.mov_m8_r8(state_reg, kOffDt, kRAX);
      continue;
    }
    if (top == 0xFu && kk == 0x18u) {
      a.movzx_r32_m8(kRAX, state_reg, x);
      a.mov_m8_r8(state_reg, kOffSt, kRAX);
      continue;
    }
    if (top == 0xFu && kk == 0x1Eu) {
      a.movzx_r32_m16(kRAX, state_reg, kOffI);
      a.movzx_r32_m8(kRDX, state_reg, x);
      a.add_r32_r32(kRAX, kRDX);
      a.and_r32_imm32(kRAX, 0x0FFFu);
      a.mov_m16_r16(state_reg, kOffI, kRAX);
      continue;
    }

    // Slow-path helper call
    a.mov_m16_imm16(state_reg, kOffPc, next_pc);
    if (win64_abi) {
      a.mov_r64_r64(kRCX, state_reg);
      a.mov_r32_imm32(kRDX, op);
    } else {
      a.mov_r64_r64(kRDI, state_reg);
      a.mov_r32_imm32(kRSI, op);
    }
    a.mov_r64_imm64(kRAX, reinterpret_cast<std::uint64_t>(&chip8_jit_helper));
    a.call_rax();

    if (top == 0xEu || (top == 0x0u && op != 0x00EEu) ||
        (top == 0xFu && (kk == 0x0Au || kk == 0x55u || kk == 0x33u))) {
      pc_written = true;
      break;
    }
  }

  if (!pc_written) {
    a.mov_m16_imm16(state_reg, kOffPc, cur_pc);
  }

  a.mov_r32_imm32(kRAX, ops);
  if (!is_leaf) {
    if (win64_abi) a.add_rsp_imm8(32);
    a.pop_r64(kRBX);
  }
  a.ret();

  (void)kR10;
  out_ops = ops;
  out_is_leaf = is_leaf;
  return a.bytes();
}

} // namespace chip8_jit
