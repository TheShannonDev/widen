// CPU abstraction: everything above this interface is independent of the translation engine
// (dynarmic today, Unicorn as a fallback if ever needed).
#pragma once
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <memory>
#include <stdexcept>
#include <string>

namespace bridge {

class GuestMemory;

// ARM register indices.
enum Reg : int { R0, R1, R2, R3, R4, R5, R6, R7, R8, R9, R10, R11, R12, SP, LR, PC };

constexpr uint32_t kCpsrThumb = 1u << 5;
// SVC immediate reserved for "return to host" (see CpuBackend::call).
constexpr uint32_t kExitSvc = 0xFFFFFF;

enum class StopReason { Halted, Fault };

struct FaultInfo {
  std::string what;
  uint32_t pc = 0;
  uint32_t addr = 0;
};

class GuestFault : public std::runtime_error {
 public:
  explicit GuestFault(const FaultInfo& f)
      : std::runtime_error(f.what), info(f) {}
  FaultInfo info;
};

class CpuBackend {
 public:
  using SvcHandler = std::function<void(CpuBackend&, uint32_t imm)>;

  explicit CpuBackend(GuestMemory& mem) : mem_(mem) {}
  virtual ~CpuBackend() = default;

  virtual uint32_t reg(int i) const = 0;
  virtual void set_reg(int i, uint32_t v) = 0;
  virtual uint32_t cpsr() const = 0;
  virtual void set_cpsr(uint32_t v) = 0;

  // Runs until halt() is called or a fault is raised.
  virtual StopReason run() = 0;
  // Callable from SVC handlers / memory callbacks (same thread).
  virtual void halt() = 0;
  // Records a fault and halts; run() then returns StopReason::Fault.
  virtual void raise_fault(const std::string& what, uint32_t addr = 0) = 0;
  virtual const FaultInfo& fault() const = 0;
  virtual void clear_fault() = 0;
  // Must be called after the guest code in [addr, addr+len) was modified.
  virtual void invalidate_code(uint32_t addr, uint32_t len) = 0;

  // Thread pointer (CP15 TPIDRURO, `mrc p15, 0, rX, c13, c0, 3`), used by TLS access sequences.
  virtual uint32_t thread_pointer() const = 0;
  virtual void set_thread_pointer(uint32_t tp) = 0;

  void set_svc_handler(SvcHandler h) { svc_handler_ = std::move(h); }
  void set_exit_stub(uint32_t addr) { exit_stub_ = addr; }

  // Calls a guest function (AAPCS, softfp: only integer args). Bit 0 of `addr` selects Thumb.
  // `sp` is the stack pointer to use; the call returns when the function returns into the exit
  // stub. Returns r0; r1 holds the high word of 64-bit results. Throws GuestFault on fault.
  uint32_t call(uint32_t addr, std::initializer_list<uint32_t> args, uint32_t sp);

 protected:
  GuestMemory& mem_;
  // Backends route every SVC here.
  void dispatch_svc(uint32_t imm);

 private:
  SvcHandler svc_handler_;
  uint32_t exit_stub_ = 0;
};

// Backend factory. `mem` must outlive the backend.
std::unique_ptr<CpuBackend> make_dynarmic_backend(GuestMemory& mem);

}  // namespace bridge
