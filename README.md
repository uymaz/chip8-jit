# chip8-jit

[![CI](https://github.com/uymaz/chip8-jit/actions/workflows/ci.yml/badge.svg)](https://github.com/uymaz/chip8-jit/actions/workflows/ci.yml)

i like emulators and wanted an excuse to hand-roll a tiny native code emitter from scratch. this benchmarks a classic `switch` loop, a computed-goto direct-threaded interpreter, and a basic-block JIT (for both Apple Silicon ARM64 and x86-64 Win64/SysV) side by side, with tests checking bit-exact parity across all three.

## how it works

- **three engines, same behavior**:
  1. `run_switch` (`include/chip8_jit/interpreters.hpp`): standard fetch-decode-execute `switch` loop.
  2. `run_threaded`: computed-goto direct-threaded dispatch (`&&op_0..&&op_F`) on Clang/GCC to cut indirect branch mispredictions.
  3. `BasicBlockJit` (`include/chip8_jit/jit.hpp`): compiles straight-line CHIP-8 basic blocks straight to native machine code (`src/jit_arm64.cpp`, `src/jit_x64.cpp`), cached in a 2048-entry table indexed by `pc >> 1`.
- **codegen split**:
  - **fast path**: `6xkk`, `7xkk`, `8xy0..8xyE`, `Annn`, `Fx07`, `Fx15`, `Fx18`, `Fx1E`, `1nnn`, `2nnn`, `00EE`, `Bnnn`, plus branchless `CSEL`/`CMOVcc` conditional skips (`3xkk`, `4xkk`, `5xy0`, `9xy0`). leaf blocks skip the stack frame altogether.
  - **slow path & self-modifying code**: `00E0`, `Cxkk`, `Dxyn`, `Ex9E`/`ExA1`, `Fx0A`, `Fx29`, `Fx33`, `Fx55`, `Fx65` call out to `chip8_jit_helper` (`extern "C"`), and `Fx55`/`Fx33` writes above `0x200` flag `smc_dirty` so stale compiled blocks get flushed and re-emitted.
- **W^X executable memory (`include/chip8_jit/jit_memory.hpp`)**: handles Apple Silicon `mmap(MAP_JIT)` + `pthread_jit_write_protect_np` + `sys_icache_invalidate`, Linux `mprotect`, and Windows `VirtualAlloc` / `VirtualProtect` / `FlushInstructionCache`.

## building & running (macOS / Linux)

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure

./build/chip8_jit_bench --instructions 50000000
```

## building & running (Windows x64)

```powershell
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure

.\build\Release\chip8_jit_bench.exe --instructions 50000000
```
