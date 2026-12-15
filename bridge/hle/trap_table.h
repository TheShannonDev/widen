// Import -> trap mapping. Every imported symbol gets a unique stub in guest memory:
//     svc #index ; bx lr
// The CPU backend reports the SVC, the table runs the 64-bit shim, and the stub's `bx lr`
// returns to the guest caller (arguments in r0-r3/stack, result in r0[:r1], softfp).
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "cpu/cpu_backend.h"
#include "mem/guest_memory.h"

namespace bridge {

class TrapTable {
 public:
  using Shim = std::function<void(CpuBackend&)>;

  static constexpr uint32_t kDefaultBase = 0xF0000000;
  static constexpr uint32_t kMaxStubs = 1u << 16;

  explicit TrapTable(GuestMemory& mem, uint32_t base = kDefaultBase);

  // Registers (or replaces) the implementation for a symbol name.
  void register_shim(const std::string& name, Shim shim);
  bool has_shim(const std::string& name) const { return shims_.count(name) != 0; }

  // Returns the guest address of the stub for `name`, creating it if needed. Names with no
  // shim resolve to a stub that logs "unimplemented import '<name>'" and faults when called.
  uint32_t resolve(const std::string& name);

  // Address of the "return to host" stub used by CpuBackend::call.
  uint32_t exit_stub() const { return base_; }

  // Symbols that were resolved but have no shim (the "missing imports" report).
  std::vector<std::string> unimplemented() const;

  // Installs the dispatcher on `cpu` and tells it where the exit stub is.
  void attach(CpuBackend& cpu);

  // Enables logging of every trap taken (name + r0-r3).
  void set_trace(bool on) { trace_ = on; }

 private:
  struct Entry {
    std::string name;
    bool implemented;
  };
  void dispatch(CpuBackend& cpu, uint32_t imm);

  GuestMemory& mem_;
  uint32_t base_;
  std::unordered_map<std::string, Shim> shims_;
  std::unordered_map<std::string, uint32_t> addr_by_name_;
  std::vector<Entry> entries_;  // index = svc imm - 1 (0 is the exit stub)
  bool trace_ = false;
};

}  // namespace bridge
