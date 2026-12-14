#include "chip8_jit/interpreters.hpp"
#include "chip8_jit/jit.hpp"
#include "chip8_jit/programs.hpp"
#include "chip8_jit/state.hpp"

#include <chrono>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

namespace {

bool states_equal(const chip8_jit::Chip8State& a, const chip8_jit::Chip8State& b) {
  return std::memcmp(a.v, b.v, sizeof(a.v)) == 0 && a.i == b.i && a.pc == b.pc &&
         std::memcmp(a.stack, b.stack, sizeof(a.stack)) == 0 && a.sp == b.sp &&
         a.delay_timer == b.delay_timer && a.sound_timer == b.sound_timer &&
         a.halted == b.halted && a.rng_state == b.rng_state &&
         a.instructions_executed == b.instructions_executed &&
         std::memcmp(a.display, b.display, sizeof(a.display)) == 0 &&
         std::memcmp(a.ram, b.ram, sizeof(a.ram)) == 0;
}

void bench_rom(const std::string& label,
               const std::vector<std::uint8_t>& rom,
               std::uint64_t instructions) {
  chip8_jit::Chip8State s_switch, s_threaded, s_jit;
  chip8_jit::load_rom(s_switch, rom);
  chip8_jit::load_rom(s_threaded, rom);
  chip8_jit::load_rom(s_jit, rom);

  const auto t0 = std::chrono::steady_clock::now();
  chip8_jit::run_switch(s_switch, instructions);
  const auto t1 = std::chrono::steady_clock::now();

  const auto t2 = std::chrono::steady_clock::now();
  chip8_jit::run_threaded(s_threaded, instructions);
  const auto t3 = std::chrono::steady_clock::now();

  chip8_jit::BasicBlockJit jit;
  const auto t4 = std::chrono::steady_clock::now();
  jit.run(s_jit, instructions);
  const auto t5 = std::chrono::steady_clock::now();

  const double ms_sw = std::chrono::duration<double, std::milli>(t1 - t0).count();
  const double ms_th = std::chrono::duration<double, std::milli>(t3 - t2).count();
  const double ms_jt = std::chrono::duration<double, std::milli>(t5 - t4).count();

  auto mips = [&](double ms) { return ms > 0.0 ? (static_cast<double>(instructions) / (ms * 1000.0)) : 0.0; };

  std::cout << "Workload: " << label << " (" << instructions << " instructions)\n\n";
  std::cout << "| Engine | Time (ms) | MIPS (M inst/s) | Speedup vs Switch | Parity |\n";
  std::cout << "|---|---:|---:|---:|:---:|\n";
  std::cout << std::fixed << std::setprecision(2);
  std::cout << "| Switch Interpreter | " << ms_sw << " | " << mips(ms_sw) << " | 1.00x | REF |\n";
  std::cout << "| Threaded (Computed-Goto) | " << ms_th << " | " << mips(ms_th) << " | "
            << (ms_th > 0.0 ? ms_sw / ms_th : 0.0) << "x | "
            << (states_equal(s_switch, s_threaded) ? "PASS" : "FAIL") << " |\n";
  std::cout << "| Basic-Block JIT | " << ms_jt << " | " << mips(ms_jt) << " | "
            << (ms_jt > 0.0 ? ms_sw / ms_jt : 0.0) << "x | "
            << (states_equal(s_switch, s_jit) ? "PASS" : "FAIL") << " |\n";
  std::cout << "  JIT stats: " << jit.compiled_blocks() << " blocks compiled, "
            << jit.code_bytes_used() << " native bytes emitted, "
            << jit.invalidations() << " invalidations\n\n";
}

} // namespace

int main(int argc, char** argv) {
  std::uint64_t alu_inst = 50'000'000;
  std::uint64_t full_inst = 10'000'000;
  for (int i = 1; i < argc; ++i) {
    if (std::string(argv[i]) == "--instructions" && i + 1 < argc) {
      alu_inst = std::stoull(argv[++i]);
      full_inst = alu_inst / 5u;
    }
  }

  bench_rom("ALU / Branch / Call Loop", chip8_jit::make_alu_bench_rom(), alu_inst);
  bench_rom("Full 35-Opcode Mix (incl. DRW/RND/BCD)", chip8_jit::make_full_isa_rom(), full_inst);
  return 0;
}
