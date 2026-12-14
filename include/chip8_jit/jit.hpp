#pragma once

#include "chip8_jit/interpreters.hpp"
#include "chip8_jit/jit_memory.hpp"
#include "chip8_jit/state.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace chip8_jit {

using JitBlockFn = std::uint32_t (*)(Chip8State* state);

struct CompiledBlock {
  JitBlockFn fn = nullptr;
  std::uint32_t code_bytes = 0;
  std::uint32_t chip8_ops = 0;
  bool is_leaf = true;
};

std::vector<std::uint8_t> emit_block_arm64(const Chip8State& state,
                                           std::uint16_t start_pc,
                                           std::uint32_t& out_ops,
                                           bool& out_is_leaf);

std::vector<std::uint8_t> emit_block_x64(const Chip8State& state,
                                         std::uint16_t start_pc,
                                         std::uint32_t& out_ops,
                                         bool& out_is_leaf,
                                         bool win64_abi);

class BasicBlockJit {
public:
  explicit BasicBlockJit(std::size_t arena_bytes = 1024u * 1024u) : arena_(arena_bytes) {}

  void invalidate_all(Chip8State* state = nullptr) noexcept {
    cache_.fill(CompiledBlock{});
    arena_.reset();
    if (state) {
      std::memset(state->code_bitmap, 0, sizeof(state->code_bitmap));
    }
    ++invalidations_;
  }

  std::uint64_t compiled_blocks() const noexcept { return compiled_blocks_; }
  std::uint64_t invalidations() const noexcept { return invalidations_; }
  std::size_t code_bytes_used() const noexcept { return arena_.bytes_used(); }

  void run(Chip8State& state, std::uint64_t target_instructions) {
    const std::uint64_t end_count = state.instructions_executed + target_instructions;

    while (state.instructions_executed < end_count && state.halted == 0u) {
      if (state.smc_dirty != 0u) {
        state.smc_dirty = 0u;
        invalidate_all(&state);
      }

      const std::uint16_t slot = static_cast<std::uint16_t>((state.pc & 0x0FFFu) >> 1);
      CompiledBlock& blk = cache_[slot];
      if (!blk.fn) {
        const std::uint16_t start_pc = state.pc;
        std::uint32_t ops = 0;
        bool is_leaf = true;
#if defined(__aarch64__) || defined(_M_ARM64)
        std::vector<std::uint8_t> code = emit_block_arm64(state, start_pc, ops, is_leaf);
#elif defined(__x86_64__) || defined(_M_X64)
  #if defined(_WIN32)
        constexpr bool kWin64 = true;
  #else
        constexpr bool kWin64 = false;
  #endif
        std::vector<std::uint8_t> code = emit_block_x64(state, start_pc, ops, is_leaf, kWin64);
#else
        run_switch(state, end_count - state.instructions_executed);
        return;
#endif
        std::uint8_t* ptr = arena_.emit(code.data(), code.size());
        if (!ptr) {
          invalidate_all(&state);
          ptr = arena_.emit(code.data(), code.size());
        }
        for (std::uint32_t k = 0; k < ops * 2u; ++k) {
          const std::uint16_t a = static_cast<std::uint16_t>((start_pc + k) & 0x0FFFu);
          state.code_bitmap[a >> 6] |= (1ull << (a & 63u));
        }
        blk.fn = reinterpret_cast<JitBlockFn>(ptr);
        blk.code_bytes = static_cast<std::uint32_t>(code.size());
        blk.chip8_ops = ops;
        blk.is_leaf = is_leaf;
        ++compiled_blocks_;
      }

      const std::uint64_t remaining = end_count - state.instructions_executed;
      if (remaining < blk.chip8_ops) {
        run_switch(state, remaining);
        break;
      }

      const std::uint32_t executed = blk.fn(&state);
      state.instructions_executed += executed;
    }
  }

private:
  ExecutableBuffer arena_;
  std::array<CompiledBlock, 2048> cache_{};
  std::uint64_t compiled_blocks_ = 0;
  std::uint64_t invalidations_ = 0;
};

} // namespace chip8_jit
