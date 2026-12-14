#include "chip8_jit/jit.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace chip8_jit {

namespace {

class Arm64Asm {
public:
  void emit32(std::uint32_t insn) {
    buf_.push_back(static_cast<std::uint8_t>(insn & 0xFFu));
    buf_.push_back(static_cast<std::uint8_t>((insn >> 8) & 0xFFu));
    buf_.push_back(static_cast<std::uint8_t>((insn >> 16) & 0xFFu));
    buf_.push_back(static_cast<std::uint8_t>((insn >> 24) & 0xFFu));
  }

  void movz_w(std::uint32_t rd, std::uint16_t imm16) {
    emit32(0x52800000u | (static_cast<std::uint32_t>(imm16) << 5) | rd);
  }

  void mov_x(std::uint32_t rd, std::uint32_t rm) {
    emit32(0xAA0003E0u | (rm << 16) | rd);
  }

  void mov_x_imm64(std::uint32_t rd, std::uint64_t val) {
    emit32(0xD2800000u | ((val & 0xFFFFu) << 5) | rd);
    emit32(0xF2A00000u | (((val >> 16) & 0xFFFFu) << 5) | rd);
    emit32(0xF2C00000u | (((val >> 32) & 0xFFFFu) << 5) | rd);
    emit32(0xF2E00000u | (((val >> 48) & 0xFFFFu) << 5) | rd);
  }

  void ldrb(std::uint32_t rt, std::uint32_t rn, std::uint32_t imm12) {
    emit32(0x39400000u | (imm12 << 10) | (rn << 5) | rt);
  }

  void strb(std::uint32_t rt, std::uint32_t rn, std::uint32_t imm12) {
    emit32(0x39000000u | (imm12 << 10) | (rn << 5) | rt);
  }

  void ldrh(std::uint32_t rt, std::uint32_t rn, std::uint32_t byte_off) {
    emit32(0x79400000u | ((byte_off >> 1) << 10) | (rn << 5) | rt);
  }

  void strh(std::uint32_t rt, std::uint32_t rn, std::uint32_t byte_off) {
    emit32(0x79000000u | ((byte_off >> 1) << 10) | (rn << 5) | rt);
  }

  void ldrh_x_reg(std::uint32_t rt, std::uint32_t rn, std::uint32_t rm_lsl1) {
    // LDRH Wt, [Xn, Xm, LSL #1]
    emit32(0x78607800u | (rm_lsl1 << 16) | (rn << 5) | rt);
  }

  void strh_x_reg(std::uint32_t rt, std::uint32_t rn, std::uint32_t rm_lsl1) {
    // STRH Wt, [Xn, Xm, LSL #1]
    emit32(0x78207800u | (rm_lsl1 << 16) | (rn << 5) | rt);
  }

  void add_x_imm(std::uint32_t rd, std::uint32_t rn, std::uint32_t imm12) {
    emit32(0x91000000u | (imm12 << 10) | (rn << 5) | rd);
  }

  void add_w_imm(std::uint32_t rd, std::uint32_t rn, std::uint32_t imm12) {
    emit32(0x11000000u | (imm12 << 10) | (rn << 5) | rd);
  }

  void sub_w_imm(std::uint32_t rd, std::uint32_t rn, std::uint32_t imm12) {
    emit32(0x51000000u | (imm12 << 10) | (rn << 5) | rd);
  }

  void add_w(std::uint32_t rd, std::uint32_t rn, std::uint32_t rm) {
    emit32(0x0B000000u | (rm << 16) | (rn << 5) | rd);
  }

  void sub_w(std::uint32_t rd, std::uint32_t rn, std::uint32_t rm) {
    emit32(0x4B000000u | (rm << 16) | (rn << 5) | rd);
  }

  void and_w(std::uint32_t rd, std::uint32_t rn, std::uint32_t rm) {
    emit32(0x0A000000u | (rm << 16) | (rn << 5) | rd);
  }

  void orr_w(std::uint32_t rd, std::uint32_t rn, std::uint32_t rm) {
    emit32(0x2A000000u | (rm << 16) | (rn << 5) | rd);
  }

  void eor_w(std::uint32_t rd, std::uint32_t rn, std::uint32_t rm) {
    emit32(0x4A000000u | (rm << 16) | (rn << 5) | rd);
  }

  void uxtb(std::uint32_t rd, std::uint32_t rn) { emit32(0x53001C00u | (rn << 5) | rd); }
  void mask_4(std::uint32_t rd, std::uint32_t rn) { emit32(0x53000C00u | (rn << 5) | rd); }
  void mask_1(std::uint32_t rd, std::uint32_t rn) { emit32(0x53000000u | (rn << 5) | rd); }
  void mask_12(std::uint32_t rd, std::uint32_t rn) { emit32(0x53002C00u | (rn << 5) | rd); }
  void lsr_1(std::uint32_t rd, std::uint32_t rn) { emit32(0x53017C00u | (rn << 5) | rd); }
  void lsr_7(std::uint32_t rd, std::uint32_t rn) { emit32(0x53077C00u | (rn << 5) | rd); }
  void lsr_8(std::uint32_t rd, std::uint32_t rn) { emit32(0x53087C00u | (rn << 5) | rd); }
  void lsl_1(std::uint32_t rd, std::uint32_t rn) { emit32(0x531F7800u | (rn << 5) | rd); }

  void cmp_w_imm(std::uint32_t rn, std::uint32_t imm12) {
    emit32(0x7100001Fu | (imm12 << 10) | (rn << 5));
  }

  void cmp_w(std::uint32_t rn, std::uint32_t rm) {
    emit32(0x6B00001Fu | (rm << 16) | (rn << 5));
  }

  void csel_w(std::uint32_t rd, std::uint32_t rn, std::uint32_t rm, std::uint32_t cond) {
    emit32(0x1A800000u | (rm << 16) | (cond << 12) | (rn << 5) | rd);
  }

  void cset_w(std::uint32_t rd, std::uint32_t cond) {
    emit32(0x1A9F07E0u | ((cond ^ 1u) << 12) | rd);
  }

  void push_x19_x30() { emit32(0xA9BF7BF3u); }
  void pop_x19_x30() { emit32(0xA8C17BF3u); }
  void blr(std::uint32_t rn) { emit32(0xD63F0000u | (rn << 5)); }
  void ret() { emit32(0xD65F03C0u); }

  const std::vector<std::uint8_t>& bytes() const noexcept { return buf_; }

private:
  std::vector<std::uint8_t> buf_;
};

constexpr std::uint32_t kCondEQ = 0u;
constexpr std::uint32_t kCondNE = 1u;
constexpr std::uint32_t kCondHS = 2u;

bool needs_helper(std::uint16_t op) noexcept {
  const std::uint8_t top = static_cast<std::uint8_t>(op >> 12);
  const std::uint8_t kk = static_cast<std::uint8_t>(op & 0xFFu);
  if (top == 0x0u && op != 0x00EEu) return true;
  if (top == 0xCu || top == 0xDu || top == 0xEu) return true;
  if (top == 0xFu && kk != 0x07u && kk != 0x15u && kk != 0x18u && kk != 0x1Eu) return true;
  return false;
}

} // namespace

std::vector<std::uint8_t> emit_block_arm64(const Chip8State& state,
                                           std::uint16_t start_pc,
                                           std::uint32_t& out_ops,
                                           bool& out_is_leaf) {
  constexpr std::uint32_t kMaxBlockOps = 32u;

  // Pre-scan block boundaries to decide whether stack frame is needed for helper calls.
  bool is_leaf = true;
  std::uint16_t scan_pc = start_pc;
  std::uint32_t scan_ops = 0;
  while (scan_ops < kMaxBlockOps) {
    const std::uint16_t op = static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(state.ram[scan_pc & 0x0FFFu]) << 8) |
        state.ram[(scan_pc + 1u) & 0x0FFFu]);
    ++scan_ops;
    const std::uint8_t top = static_cast<std::uint8_t>(op >> 12);
    if (needs_helper(op)) is_leaf = false;
    scan_pc = static_cast<std::uint16_t>((scan_pc + 2u) & 0x0FFFu);
    const std::uint8_t kk = static_cast<std::uint8_t>(op & 0xFFu);
    if (op == 0x00EEu || top == 0x1u || top == 0x2u || top == 0x3u || top == 0x4u ||
        top == 0x5u || top == 0x9u || top == 0xBu || top == 0xEu ||
        (top == 0x0u && op != 0x00EEu) || (top == 0xFu && (kk == 0x0Au || kk == 0x55u || kk == 0x33u))) {
      break;
    }
  }

  Arm64Asm a;
  const std::uint32_t x_state = is_leaf ? 0u : 19u;
  if (!is_leaf) {
    a.push_x19_x30();
    a.mov_x(19u, 0u);
  }

  std::uint16_t cur_pc = start_pc;
  std::uint32_t ops = 0;
  bool pc_written = false;

  constexpr std::uint32_t kOffI = static_cast<std::uint32_t>(offsetof(Chip8State, i));
  constexpr std::uint32_t kOffPc = static_cast<std::uint32_t>(offsetof(Chip8State, pc));
  constexpr std::uint32_t kOffStack = static_cast<std::uint32_t>(offsetof(Chip8State, stack));
  constexpr std::uint32_t kOffSp = static_cast<std::uint32_t>(offsetof(Chip8State, sp));
  constexpr std::uint32_t kOffDt = static_cast<std::uint32_t>(offsetof(Chip8State, delay_timer));
  constexpr std::uint32_t kOffSt = static_cast<std::uint32_t>(offsetof(Chip8State, sound_timer));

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
      // sp = (sp - 1) & 0x0F; pc = stack[sp];
      a.ldrb(9u, x_state, kOffSp);
      a.sub_w_imm(9u, 9u, 1u);
      a.mask_4(9u, 9u);
      a.strb(9u, x_state, kOffSp);
      a.add_x_imm(10u, x_state, kOffStack);
      a.ldrh_x_reg(11u, 10u, 9u);
      a.strh(11u, x_state, kOffPc);
      pc_written = true;
      break;
    }

    if (top == 0x1u) {
      a.movz_w(9u, nnn);
      a.strh(9u, x_state, kOffPc);
      pc_written = true;
      break;
    }

    if (top == 0x2u) {
      // stack[sp & 0xF] = next_pc; sp = (sp + 1) & 0xF; pc = nnn;
      a.ldrb(9u, x_state, kOffSp);
      a.mask_4(9u, 9u);
      a.add_x_imm(10u, x_state, kOffStack);
      a.movz_w(11u, next_pc);
      a.strh_x_reg(11u, 10u, 9u);
      a.add_w_imm(9u, 9u, 1u);
      a.mask_4(9u, 9u);
      a.strb(9u, x_state, kOffSp);
      a.movz_w(11u, nnn);
      a.strh(11u, x_state, kOffPc);
      pc_written = true;
      break;
    }

    if (top == 0x3u || top == 0x4u) {
      const std::uint16_t skip_pc = static_cast<std::uint16_t>((next_pc + 2u) & 0x0FFFu);
      a.ldrb(9u, x_state, x);
      a.cmp_w_imm(9u, kk);
      a.movz_w(10u, skip_pc);
      a.movz_w(11u, next_pc);
      a.csel_w(9u, 10u, 11u, (top == 0x3u) ? kCondEQ : kCondNE);
      a.strh(9u, x_state, kOffPc);
      pc_written = true;
      break;
    }

    if (top == 0x5u || top == 0x9u) {
      const std::uint16_t skip_pc = static_cast<std::uint16_t>((next_pc + 2u) & 0x0FFFu);
      a.ldrb(9u, x_state, x);
      a.ldrb(10u, x_state, y);
      a.cmp_w(9u, 10u);
      a.movz_w(11u, skip_pc);
      a.movz_w(12u, next_pc);
      a.csel_w(9u, 11u, 12u, (top == 0x5u) ? kCondEQ : kCondNE);
      a.strh(9u, x_state, kOffPc);
      pc_written = true;
      break;
    }

    if (top == 0x6u) {
      a.movz_w(9u, kk);
      a.strb(9u, x_state, x);
      continue;
    }

    if (top == 0x7u) {
      a.ldrb(9u, x_state, x);
      a.add_w_imm(9u, 9u, kk);
      a.strb(9u, x_state, x);
      continue;
    }

    if (top == 0x8u) {
      const std::uint8_t sub = static_cast<std::uint8_t>(op & 0x0Fu);
      a.ldrb(9u, x_state, x);
      a.ldrb(10u, x_state, y);
      switch (sub) {
        case 0x0u: a.strb(10u, x_state, x); break;
        case 0x1u: a.orr_w(9u, 9u, 10u); a.strb(9u, x_state, x); break;
        case 0x2u: a.and_w(9u, 9u, 10u); a.strb(9u, x_state, x); break;
        case 0x3u: a.eor_w(9u, 9u, 10u); a.strb(9u, x_state, x); break;
        case 0x4u:
          a.add_w(11u, 9u, 10u);
          a.strb(11u, x_state, x);
          a.lsr_8(11u, 11u);
          a.strb(11u, x_state, 15u);
          break;
        case 0x5u:
          a.sub_w(11u, 9u, 10u);
          a.strb(11u, x_state, x);
          a.cmp_w(9u, 10u);
          a.cset_w(11u, kCondHS);
          a.strb(11u, x_state, 15u);
          break;
        case 0x6u:
          a.mask_1(11u, 9u);
          a.lsr_1(12u, 9u);
          a.strb(12u, x_state, x);
          a.strb(11u, x_state, 15u);
          break;
        case 0x7u:
          a.sub_w(11u, 10u, 9u);
          a.strb(11u, x_state, x);
          a.cmp_w(10u, 9u);
          a.cset_w(11u, kCondHS);
          a.strb(11u, x_state, 15u);
          break;
        case 0xEu:
          a.lsr_7(11u, 9u);
          a.lsl_1(12u, 9u);
          a.strb(12u, x_state, x);
          a.strb(11u, x_state, 15u);
          break;
        default: break;
      }
      continue;
    }

    if (top == 0xAu) {
      a.movz_w(9u, nnn);
      a.strh(9u, x_state, kOffI);
      continue;
    }

    if (top == 0xBu) {
      a.ldrb(9u, x_state, 0u);
      a.add_w_imm(9u, 9u, nnn);
      a.mask_12(9u, 9u);
      a.strh(9u, x_state, kOffPc);
      pc_written = true;
      break;
    }

    if (top == 0xFu && kk == 0x07u) {
      a.ldrb(9u, x_state, kOffDt);
      a.strb(9u, x_state, x);
      continue;
    }
    if (top == 0xFu && kk == 0x15u) {
      a.ldrb(9u, x_state, x);
      a.strb(9u, x_state, kOffDt);
      continue;
    }
    if (top == 0xFu && kk == 0x18u) {
      a.ldrb(9u, x_state, x);
      a.strb(9u, x_state, kOffSt);
      continue;
    }
    if (top == 0xFu && kk == 0x1Eu) {
      a.ldrh(9u, x_state, kOffI);
      a.ldrb(10u, x_state, x);
      a.add_w(9u, 9u, 10u);
      a.mask_12(9u, 9u);
      a.strh(9u, x_state, kOffI);
      continue;
    }

    // Slow-path helper call: update state->pc to next_pc first, then call chip8_jit_helper(state, op).
    a.movz_w(9u, next_pc);
    a.strh(9u, x_state, kOffPc);
    a.mov_x(0u, x_state);
    a.movz_w(1u, op);
    a.mov_x_imm64(16u, reinterpret_cast<std::uint64_t>(&chip8_jit_helper));
    a.blr(16u);

    if (top == 0xEu || (top == 0x0u && op != 0x00EEu) ||
        (top == 0xFu && (kk == 0x0Au || kk == 0x55u || kk == 0x33u))) {
      pc_written = true;
      break;
    }
  }

  if (!pc_written) {
    a.movz_w(9u, cur_pc);
    a.strh(9u, x_state, kOffPc);
  }

  a.movz_w(0u, static_cast<std::uint16_t>(ops));
  if (!is_leaf) {
    a.pop_x19_x30();
  }
  a.ret();

  out_ops = ops;
  out_is_leaf = is_leaf;
  return a.bytes();
}

} // namespace chip8_jit
