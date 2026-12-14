#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <span>
#include <string>
#include <vector>

namespace chip8_jit {

inline constexpr std::uint16_t kProgramStart = 0x0200u;
inline constexpr std::uint16_t kFontStart = 0x0050u;
inline constexpr std::size_t kDisplayWidth = 64;
inline constexpr std::size_t kDisplayHeight = 32;
inline constexpr std::size_t kRamSize = 4096;

struct Chip8State {
  std::uint8_t v[16]{};
  std::uint16_t i = 0;
  std::uint16_t pc = kProgramStart;
  std::uint16_t stack[16]{};
  std::uint8_t sp = 0;
  std::uint8_t delay_timer = 0;
  std::uint8_t sound_timer = 0;
  std::uint8_t halted = 0;
  std::uint8_t smc_dirty = 0;
  std::uint8_t keys[16]{};
  std::uint8_t pad_[7]{};
  std::uint64_t rng_state = 0x9E3779B97F4A7C15ull;
  std::uint64_t instructions_executed = 0;
  std::uint8_t display[kDisplayWidth * kDisplayHeight]{};
  std::uint8_t ram[kRamSize]{};
  std::uint64_t code_bitmap[kRamSize / 64]{};
};

static_assert(std::is_standard_layout_v<Chip8State>);
static_assert(offsetof(Chip8State, v) == 0);
static_assert(offsetof(Chip8State, i) == 16);
static_assert(offsetof(Chip8State, pc) == 18);
static_assert(offsetof(Chip8State, stack) == 20);
static_assert(offsetof(Chip8State, sp) == 52);
static_assert(offsetof(Chip8State, delay_timer) == 53);
static_assert(offsetof(Chip8State, sound_timer) == 54);
static_assert(offsetof(Chip8State, halted) == 55);
static_assert(offsetof(Chip8State, smc_dirty) == 56);
static_assert(offsetof(Chip8State, keys) == 57);
static_assert(offsetof(Chip8State, rng_state) == 80);
static_assert(offsetof(Chip8State, instructions_executed) == 88);
static_assert(offsetof(Chip8State, display) == 96);
static_assert(offsetof(Chip8State, ram) == 2144);

inline constexpr std::array<std::uint8_t, 80> kChip8Font = {
    0xF0, 0x90, 0x90, 0x90, 0xF0, // 0
    0x20, 0x60, 0x20, 0x20, 0x70, // 1
    0xF0, 0x10, 0xF0, 0x80, 0xF0, // 2
    0xF0, 0x10, 0xF0, 0x10, 0xF0, // 3
    0x90, 0x90, 0xF0, 0x10, 0x10, // 4
    0xF0, 0x80, 0xF0, 0x10, 0xF0, // 5
    0xF0, 0x80, 0xF0, 0x90, 0xF0, // 6
    0xF0, 0x10, 0x20, 0x40, 0x40, // 7
    0xF0, 0x90, 0xF0, 0x90, 0xF0, // 8
    0xF0, 0x90, 0xF0, 0x10, 0xF0, // 9
    0xF0, 0x90, 0xF0, 0x90, 0x90, // A
    0xE0, 0x90, 0xE0, 0x90, 0xE0, // B
    0xF0, 0x80, 0x80, 0x80, 0xF0, // C
    0xE0, 0x90, 0x90, 0x90, 0xE0, // D
    0xF0, 0x80, 0xF0, 0x80, 0xF0, // E
    0xF0, 0x80, 0xF0, 0x80, 0x80  // F
};

inline void reset_state(Chip8State& s, std::uint64_t rng_seed = 0x9E3779B97F4A7C15ull) noexcept {
  s = Chip8State{};
  s.rng_state = rng_seed;
  std::memcpy(s.ram + kFontStart, kChip8Font.data(), kChip8Font.size());
}

inline bool load_rom(Chip8State& s, std::span<const std::uint8_t> rom, std::uint64_t rng_seed = 0x9E3779B97F4A7C15ull) noexcept {
  if (rom.empty() || kProgramStart + rom.size() > kRamSize) {
    return false;
  }
  reset_state(s, rng_seed);
  std::memcpy(s.ram + kProgramStart, rom.data(), rom.size());
  return true;
}

inline bool load_rom_file(Chip8State& s, const std::string& path, std::uint64_t rng_seed = 0x9E3779B97F4A7C15ull) {
  std::ifstream ifs(path, std::ios::binary | std::ios::ate);
  if (!ifs) return false;
  const std::streamsize sz = ifs.tellg();
  if (sz <= 0) return false;
  std::vector<std::uint8_t> buf(static_cast<std::size_t>(sz));
  ifs.seekg(0, std::ios::beg);
  if (!ifs.read(reinterpret_cast<char*>(buf.data()), sz)) return false;
  return load_rom(s, buf, rng_seed);
}

inline std::uint8_t next_rng_byte(Chip8State& s) noexcept {
  std::uint64_t x = s.rng_state;
  x ^= x >> 12;
  x ^= x << 25;
  x ^= x >> 27;
  s.rng_state = x;
  return static_cast<std::uint8_t>(((x * 0x2545F4914F6CDD1Dull) >> 56) & 0xFFu);
}

// Slow-path opcode handler shared by switch, threaded, and JIT fallback trampolines.
// Assumes state->pc has already been advanced to next_pc (op_pc + 2).
extern "C" inline void chip8_jit_helper(Chip8State* state, std::uint16_t op) noexcept {
  const std::uint8_t x = static_cast<std::uint8_t>((op >> 8) & 0x0Fu);
  const std::uint8_t y = static_cast<std::uint8_t>((op >> 4) & 0x0Fu);
  const std::uint8_t kk = static_cast<std::uint8_t>(op & 0xFFu);
  const std::uint8_t n = static_cast<std::uint8_t>(op & 0x0Fu);

  switch (op & 0xF000u) {
    case 0x0000u: {
      if (op == 0x00E0u) {
        std::memset(state->display, 0, sizeof(state->display));
      } else {
        state->halted = 1u;
      }
      break;
    }
    case 0xC000u: {
      state->v[x] = static_cast<std::uint8_t>(next_rng_byte(*state) & kk);
      break;
    }
    case 0xD000u: {
      const std::uint8_t vx = state->v[x] & 63u;
      const std::uint8_t vy = state->v[y] & 31u;
      state->v[15] = 0u;
      for (std::uint8_t row = 0; row < n; ++row) {
        const std::uint8_t py = static_cast<std::uint8_t>(vy + row);
        if (py >= kDisplayHeight) break;
        const std::uint16_t addr = static_cast<std::uint16_t>((state->i + row) & 0x0FFFu);
        const std::uint8_t sprite = state->ram[addr];
        for (std::uint8_t bit = 0; bit < 8u; ++bit) {
          if ((sprite & (0x80u >> bit)) != 0u) {
            const std::uint8_t px = static_cast<std::uint8_t>(vx + bit);
            if (px >= kDisplayWidth) break;
            std::uint8_t& cell = state->display[static_cast<std::size_t>(py) * kDisplayWidth + px];
            if (cell != 0u) state->v[15] = 1u;
            cell ^= 1u;
          }
        }
      }
      break;
    }
    case 0xE000u: {
      const std::uint8_t key = state->v[x] & 0x0Fu;
      if (kk == 0x9Eu) {
        if (state->keys[key] != 0u) state->pc = static_cast<std::uint16_t>((state->pc + 2u) & 0x0FFFu);
      } else if (kk == 0xA1u) {
        if (state->keys[key] == 0u) state->pc = static_cast<std::uint16_t>((state->pc + 2u) & 0x0FFFu);
      }
      break;
    }
    case 0xF000u: {
      switch (kk) {
        case 0x0Au: {
          bool pressed = false;
          for (std::uint8_t k = 0; k < 16u; ++k) {
            if (state->keys[k] != 0u) {
              state->v[x] = k;
              pressed = true;
              break;
            }
          }
          if (!pressed) {
            state->pc = static_cast<std::uint16_t>((state->pc - 2u) & 0x0FFFu);
          }
          break;
        }
        case 0x29u: {
          state->i = static_cast<std::uint16_t>(kFontStart + (state->v[x] & 0x0Fu) * 5u);
          break;
        }
        case 0x33u: {
          const std::uint8_t val = state->v[x];
          const std::uint16_t base = state->i;
          const std::uint16_t a0 = base & 0x0FFFu;
          const std::uint16_t a1 = (base + 1u) & 0x0FFFu;
          const std::uint16_t a2 = (base + 2u) & 0x0FFFu;
          state->ram[a0] = static_cast<std::uint8_t>(val / 100u);
          state->ram[a1] = static_cast<std::uint8_t>((val / 10u) % 10u);
          state->ram[a2] = static_cast<std::uint8_t>(val % 10u);
          if (((state->code_bitmap[a0 >> 6] >> (a0 & 63u)) & 1ull) ||
              ((state->code_bitmap[a1 >> 6] >> (a1 & 63u)) & 1ull) ||
              ((state->code_bitmap[a2 >> 6] >> (a2 & 63u)) & 1ull)) {
            state->smc_dirty = 1u;
          }
          break;
        }
        case 0x55u: {
          const std::uint16_t base = state->i;
          for (std::uint8_t r = 0; r <= x; ++r) {
            const std::uint16_t a = static_cast<std::uint16_t>((base + r) & 0x0FFFu);
            state->ram[a] = state->v[r];
            if ((state->code_bitmap[a >> 6] >> (a & 63u)) & 1ull) {
              state->smc_dirty = 1u;
            }
          }
          break;
        }
        case 0x65u: {
          const std::uint16_t base = state->i;
          for (std::uint8_t r = 0; r <= x; ++r) {
            state->v[r] = state->ram[(base + r) & 0x0FFFu];
          }
          break;
        }
        default:
          break;
      }
      break;
    }
    default:
      break;
  }
}

} // namespace chip8_jit
