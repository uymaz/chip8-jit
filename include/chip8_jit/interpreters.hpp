#pragma once

#include "chip8_jit/state.hpp"

#include <cstdint>

namespace chip8_jit {

inline void step_single_chip8(Chip8State& s) noexcept {
  const std::uint16_t pc = s.pc;
  const std::uint16_t op = static_cast<std::uint16_t>(
      (static_cast<std::uint16_t>(s.ram[pc & 0x0FFFu]) << 8) | s.ram[(pc + 1u) & 0x0FFFu]);
  s.pc = static_cast<std::uint16_t>((pc + 2u) & 0x0FFFu);
  ++s.instructions_executed;

  const std::uint8_t x = static_cast<std::uint8_t>((op >> 8) & 0x0Fu);
  const std::uint8_t y = static_cast<std::uint8_t>((op >> 4) & 0x0Fu);
  const std::uint8_t kk = static_cast<std::uint8_t>(op & 0xFFu);
  const std::uint16_t nnn = static_cast<std::uint16_t>(op & 0x0FFFu);

  switch (op >> 12) {
    case 0x0u: {
      if (op == 0x00EEu) {
        s.sp = static_cast<std::uint8_t>((s.sp - 1u) & 0x0Fu);
        s.pc = s.stack[s.sp];
      } else {
        chip8_jit_helper(&s, op);
      }
      break;
    }
    case 0x1u: s.pc = nnn; break;
    case 0x2u:
      s.stack[s.sp & 0x0Fu] = s.pc;
      s.sp = static_cast<std::uint8_t>((s.sp + 1u) & 0x0Fu);
      s.pc = nnn;
      break;
    case 0x3u:
      if (s.v[x] == kk) s.pc = static_cast<std::uint16_t>((s.pc + 2u) & 0x0FFFu);
      break;
    case 0x4u:
      if (s.v[x] != kk) s.pc = static_cast<std::uint16_t>((s.pc + 2u) & 0x0FFFu);
      break;
    case 0x5u:
      if (s.v[x] == s.v[y]) s.pc = static_cast<std::uint16_t>((s.pc + 2u) & 0x0FFFu);
      break;
    case 0x6u: s.v[x] = kk; break;
    case 0x7u: s.v[x] = static_cast<std::uint8_t>(s.v[x] + kk); break;
    case 0x8u: {
      switch (op & 0x0Fu) {
        case 0x0u: s.v[x] = s.v[y]; break;
        case 0x1u: s.v[x] |= s.v[y]; break;
        case 0x2u: s.v[x] &= s.v[y]; break;
        case 0x3u: s.v[x] ^= s.v[y]; break;
        case 0x4u: {
          const std::uint16_t sum = static_cast<std::uint16_t>(s.v[x]) + s.v[y];
          s.v[x] = static_cast<std::uint8_t>(sum & 0xFFu);
          s.v[15] = (sum > 0xFFu) ? 1u : 0u;
          break;
        }
        case 0x5u: {
          const std::uint8_t vx = s.v[x];
          const std::uint8_t vy = s.v[y];
          s.v[x] = static_cast<std::uint8_t>(vx - vy);
          s.v[15] = (vx >= vy) ? 1u : 0u;
          break;
        }
        case 0x6u: {
          const std::uint8_t vx = s.v[x];
          s.v[x] = static_cast<std::uint8_t>(vx >> 1);
          s.v[15] = static_cast<std::uint8_t>(vx & 1u);
          break;
        }
        case 0x7u: {
          const std::uint8_t vx = s.v[x];
          const std::uint8_t vy = s.v[y];
          s.v[x] = static_cast<std::uint8_t>(vy - vx);
          s.v[15] = (vy >= vx) ? 1u : 0u;
          break;
        }
        case 0xEu: {
          const std::uint8_t vx = s.v[x];
          s.v[x] = static_cast<std::uint8_t>(vx << 1);
          s.v[15] = static_cast<std::uint8_t>(vx >> 7);
          break;
        }
        default: break;
      }
      break;
    }
    case 0x9u:
      if (s.v[x] != s.v[y]) s.pc = static_cast<std::uint16_t>((s.pc + 2u) & 0x0FFFu);
      break;
    case 0xAu: s.i = nnn; break;
    case 0xBu: s.pc = static_cast<std::uint16_t>((nnn + s.v[0]) & 0x0FFFu); break;
    case 0xCu:
    case 0xDu:
    case 0xEu:
      chip8_jit_helper(&s, op);
      break;
    case 0xFu: {
      switch (kk) {
        case 0x07u: s.v[x] = s.delay_timer; break;
        case 0x15u: s.delay_timer = s.v[x]; break;
        case 0x18u: s.sound_timer = s.v[x]; break;
        case 0x1Eu: s.i = static_cast<std::uint16_t>((s.i + s.v[x]) & 0x0FFFu); break;
        default: chip8_jit_helper(&s, op); break;
      }
      break;
    }
    default: break;
  }
}

inline void run_switch(Chip8State& s, std::uint64_t num_instructions) noexcept {
  for (std::uint64_t n = 0; n < num_instructions && s.halted == 0u; ++n) {
    step_single_chip8(s);
  }
}

inline void run_threaded(Chip8State& s, std::uint64_t num_instructions) noexcept {
#if defined(__GNUC__) || defined(__clang__)
  #if defined(__clang__)
    #pragma clang diagnostic push
    #pragma clang diagnostic ignored "-Wgnu-label-as-value"
  #endif
  if (num_instructions == 0 || s.halted != 0u) return;

  static const void* const kDispatch[16] = {
      &&op_0, &&op_1, &&op_2, &&op_3, &&op_4, &&op_5, &&op_6, &&op_7,
      &&op_8, &&op_9, &&op_A, &&op_B, &&op_C, &&op_D, &&op_E, &&op_F};

  std::uint64_t rem = num_instructions;
  std::uint16_t op = 0;
  std::uint8_t x = 0, y = 0, kk = 0;
  std::uint16_t nnn = 0;

#define THREADED_NEXT()                                                                            \
  do {                                                                                             \
    if (rem == 0 || s.halted != 0u) return;                                                        \
    --rem;                                                                                         \
    const std::uint16_t pc__ = s.pc;                                                               \
    op = static_cast<std::uint16_t>(                                                               \
        (static_cast<std::uint16_t>(s.ram[pc__ & 0x0FFFu]) << 8) | s.ram[(pc__ + 1u) & 0x0FFFu]); \
    s.pc = static_cast<std::uint16_t>((pc__ + 2u) & 0x0FFFu);                                      \
    ++s.instructions_executed;                                                                     \
    x = static_cast<std::uint8_t>((op >> 8) & 0x0Fu);                                              \
    y = static_cast<std::uint8_t>((op >> 4) & 0x0Fu);                                              \
    kk = static_cast<std::uint8_t>(op & 0xFFu);                                                    \
    nnn = static_cast<std::uint16_t>(op & 0x0FFFu);                                                \
    goto *kDispatch[op >> 12];                                                                     \
  } while (false)

  THREADED_NEXT();

op_0:
  if (op == 0x00EEu) {
    s.sp = static_cast<std::uint8_t>((s.sp - 1u) & 0x0Fu);
    s.pc = s.stack[s.sp];
  } else {
    chip8_jit_helper(&s, op);
  }
  THREADED_NEXT();
op_1:
  s.pc = nnn;
  THREADED_NEXT();
op_2:
  s.stack[s.sp & 0x0Fu] = s.pc;
  s.sp = static_cast<std::uint8_t>((s.sp + 1u) & 0x0Fu);
  s.pc = nnn;
  THREADED_NEXT();
op_3:
  if (s.v[x] == kk) s.pc = static_cast<std::uint16_t>((s.pc + 2u) & 0x0FFFu);
  THREADED_NEXT();
op_4:
  if (s.v[x] != kk) s.pc = static_cast<std::uint16_t>((s.pc + 2u) & 0x0FFFu);
  THREADED_NEXT();
op_5:
  if (s.v[x] == s.v[y]) s.pc = static_cast<std::uint16_t>((s.pc + 2u) & 0x0FFFu);
  THREADED_NEXT();
op_6:
  s.v[x] = kk;
  THREADED_NEXT();
op_7:
  s.v[x] = static_cast<std::uint8_t>(s.v[x] + kk);
  THREADED_NEXT();
op_8:
  switch (op & 0x0Fu) {
    case 0x0u: s.v[x] = s.v[y]; break;
    case 0x1u: s.v[x] |= s.v[y]; break;
    case 0x2u: s.v[x] &= s.v[y]; break;
    case 0x3u: s.v[x] ^= s.v[y]; break;
    case 0x4u: {
      const std::uint16_t sum = static_cast<std::uint16_t>(s.v[x]) + s.v[y];
      s.v[x] = static_cast<std::uint8_t>(sum & 0xFFu);
      s.v[15] = (sum > 0xFFu) ? 1u : 0u;
      break;
    }
    case 0x5u: {
      const std::uint8_t vx = s.v[x], vy = s.v[y];
      s.v[x] = static_cast<std::uint8_t>(vx - vy);
      s.v[15] = (vx >= vy) ? 1u : 0u;
      break;
    }
    case 0x6u: {
      const std::uint8_t vx = s.v[x];
      s.v[x] = static_cast<std::uint8_t>(vx >> 1);
      s.v[15] = static_cast<std::uint8_t>(vx & 1u);
      break;
    }
    case 0x7u: {
      const std::uint8_t vx = s.v[x], vy = s.v[y];
      s.v[x] = static_cast<std::uint8_t>(vy - vx);
      s.v[15] = (vy >= vx) ? 1u : 0u;
      break;
    }
    case 0xEu: {
      const std::uint8_t vx = s.v[x];
      s.v[x] = static_cast<std::uint8_t>(vx << 1);
      s.v[15] = static_cast<std::uint8_t>(vx >> 7);
      break;
    }
    default: break;
  }
  THREADED_NEXT();
op_9:
  if (s.v[x] != s.v[y]) s.pc = static_cast<std::uint16_t>((s.pc + 2u) & 0x0FFFu);
  THREADED_NEXT();
op_A:
  s.i = nnn;
  THREADED_NEXT();
op_B:
  s.pc = static_cast<std::uint16_t>((nnn + s.v[0]) & 0x0FFFu);
  THREADED_NEXT();
op_C:
case_slow_c:
  chip8_jit_helper(&s, op);
  THREADED_NEXT();
op_D:
  goto case_slow_c;
op_E:
  goto case_slow_c;
op_F:
  switch (kk) {
    case 0x07u: s.v[x] = s.delay_timer; break;
    case 0x15u: s.delay_timer = s.v[x]; break;
    case 0x18u: s.sound_timer = s.v[x]; break;
    case 0x1Eu: s.i = static_cast<std::uint16_t>((s.i + s.v[x]) & 0x0FFFu); break;
    default: chip8_jit_helper(&s, op); break;
  }
  THREADED_NEXT();

#undef THREADED_NEXT
  #if defined(__clang__)
    #pragma clang diagnostic pop
  #endif
#else
  run_switch(s, num_instructions);
#endif
}

} // namespace chip8_jit
