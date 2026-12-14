#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>

#if defined(_WIN32)
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
#elif defined(__APPLE__)
  #include <libkern/OSCacheControl.h>
  #include <pthread.h>
  #include <sys/mman.h>
#else
  #include <sys/mman.h>
#endif

namespace chip8_jit {

// RAII executable memory arena handling Apple Silicon MAP_JIT W^X transitions and I-cache invalidation.
class ExecutableBuffer {
public:
  explicit ExecutableBuffer(std::size_t capacity_bytes = 1024u * 1024u) : capacity_(capacity_bytes) {
#if defined(_WIN32)
    base_ = static_cast<std::uint8_t*>(
        ::VirtualAlloc(nullptr, capacity_, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!base_) throw std::runtime_error("VirtualAlloc failed for JIT buffer");
#elif defined(__APPLE__)
    void* p = ::mmap(nullptr,
                     capacity_,
                     PROT_READ | PROT_WRITE | PROT_EXEC,
                     MAP_PRIVATE | MAP_ANON | MAP_JIT,
                     -1,
                     0);
    if (p == MAP_FAILED) {
      throw std::runtime_error("mmap(MAP_JIT) failed for JIT buffer");
    }
    base_ = static_cast<std::uint8_t*>(p);
#else
    void* p = ::mmap(nullptr, capacity_, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p == MAP_FAILED) {
      throw std::runtime_error("mmap failed for JIT buffer");
    }
    base_ = static_cast<std::uint8_t*>(p);
#endif
  }

  ~ExecutableBuffer() {
    if (!base_) return;
#if defined(_WIN32)
    ::VirtualFree(base_, 0, MEM_RELEASE);
#else
    ::munmap(base_, capacity_);
#endif
    base_ = nullptr;
  }

  ExecutableBuffer(const ExecutableBuffer&) = delete;
  ExecutableBuffer& operator=(const ExecutableBuffer&) = delete;

  void reset() noexcept { offset_ = 0; }
  std::size_t bytes_used() const noexcept { return offset_; }
  std::size_t capacity() const noexcept { return capacity_; }

  std::uint8_t* emit(const std::uint8_t* code, std::size_t bytes) {
    const std::size_t aligned_off = (offset_ + 15u) & ~std::size_t(15u);
    if (aligned_off + bytes > capacity_) {
      return nullptr;
    }
    std::uint8_t* dst = base_ + aligned_off;
#if defined(_WIN32)
    DWORD old_prot = 0;
    ::VirtualProtect(base_, capacity_, PAGE_READWRITE, &old_prot);
    std::memcpy(dst, code, bytes);
    ::VirtualProtect(base_, capacity_, PAGE_EXECUTE_READ, &old_prot);
    ::FlushInstructionCache(::GetCurrentProcess(), dst, bytes);
#elif defined(__APPLE__)
    ::pthread_jit_write_protect_np(0);
    std::memcpy(dst, code, bytes);
    ::pthread_jit_write_protect_np(1);
    ::sys_icache_invalidate(dst, bytes);
#else
    ::mprotect(base_, capacity_, PROT_READ | PROT_WRITE);
    std::memcpy(dst, code, bytes);
    ::mprotect(base_, capacity_, PROT_READ | PROT_EXEC);
    __builtin___clear_cache(reinterpret_cast<char*>(dst), reinterpret_cast<char*>(dst + bytes));
#endif
    offset_ = aligned_off + bytes;
    return dst;
  }

private:
  std::uint8_t* base_ = nullptr;
  std::size_t capacity_ = 0;
  std::size_t offset_ = 0;
};

} // namespace chip8_jit
