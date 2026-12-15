// dynarmic (A32 frontend) implementation of CpuBackend.
#include <cstdio>

#include "cpu/cpu_backend.h"
#include "dynarmic/interface/A32/a32.h"
#include "dynarmic/interface/A32/config.h"
#include "dynarmic/interface/A32/coprocessor.h"
#include "mem/guest_memory.h"

namespace bridge {
namespace {

using Dynarmic::A32::Exception;
using Dynarmic::A32::CoprocReg;

// CP15 with only the thread-id registers: TPIDRURW (c13,c0,2) and TPIDRURO (c13,c0,3) read
// the same per-CPU thread pointer. Everything else raises a coprocessor exception.
class Cp15 final : public Dynarmic::A32::Coprocessor {
 public:
  uint32_t tp = 0;
  std::optional<Callback> CompileInternalOperation(bool, unsigned, CoprocReg, CoprocReg, CoprocReg, unsigned) override { return std::nullopt; }
  CallbackOrAccessOneWord CompileSendOneWord(bool two, unsigned opc1, CoprocReg crn, CoprocReg crm, unsigned opc2) override {
    if (!two && opc1 == 0 && crn == CoprocReg::C13 && crm == CoprocReg::C0 && (opc2 == 2 || opc2 == 3)) return &tp;
    return std::monostate{};
  }
  CallbackOrAccessTwoWords CompileSendTwoWords(bool, unsigned, CoprocReg) override { return std::monostate{}; }
  CallbackOrAccessOneWord CompileGetOneWord(bool two, unsigned opc1, CoprocReg crn, CoprocReg crm, unsigned opc2) override {
    if (!two && opc1 == 0 && crn == CoprocReg::C13 && crm == CoprocReg::C0 && (opc2 == 2 || opc2 == 3)) return &tp;
    return std::monostate{};
  }
  CallbackOrAccessTwoWords CompileGetTwoWords(bool, unsigned, CoprocReg) override { return std::monostate{}; }
  std::optional<Callback> CompileLoadWords(bool, bool, CoprocReg, std::optional<std::uint8_t>) override { return std::nullopt; }
  std::optional<Callback> CompileStoreWords(bool, bool, CoprocReg, std::optional<std::uint8_t>) override { return std::nullopt; }
};

class DynarmicBackend final : public CpuBackend, private Dynarmic::A32::UserCallbacks {
 public:
  explicit DynarmicBackend(GuestMemory& mem) : CpuBackend(mem) {
    Dynarmic::A32::UserConfig cfg;
    cfg.callbacks = this;
    cfg.enable_cycle_counting = false;
    cfg.always_little_endian = true;
    cfg.define_unpredictable_behaviour = true;
    cfg.code_cache_size = 64 * 1024 * 1024;
    cp15_ = std::make_shared<Cp15>();
    cfg.coprocessors[15] = cp15_;
    jit_ = std::make_unique<Dynarmic::A32::Jit>(cfg);
  }

  uint32_t reg(int i) const override { return jit_->Regs()[i]; }
  void set_reg(int i, uint32_t v) override { jit_->Regs()[i] = v; }
  uint32_t cpsr() const override { return jit_->Cpsr(); }
  void set_cpsr(uint32_t v) override { jit_->SetCpsr(v); }

  uint32_t thread_pointer() const override { return cp15_->tp; }
  void set_thread_pointer(uint32_t tp) override { cp15_->tp = tp; }

  StopReason run() override {
    jit_->ClearHalt();
    for (;;) {
      jit_->Run();
      if (fault_set_) return StopReason::Fault;
      if (halt_requested_) {
        halt_requested_ = false;
        return StopReason::Halted;
      }
    }
  }
  void halt() override {
    halt_requested_ = true;
    jit_->HaltExecution();
  }
  void raise_fault(const std::string& what, uint32_t addr) override {
    if (!fault_set_) {
      fault_.what = what;
      fault_.pc = jit_->Regs()[PC];
      fault_.addr = addr;
      fault_set_ = true;
    }
    jit_->HaltExecution();
  }
  const FaultInfo& fault() const override { return fault_; }
  void clear_fault() override {
    fault_set_ = false;
    fault_ = {};
  }
  void invalidate_code(uint32_t addr, uint32_t len) override { jit_->InvalidateCacheRange(addr, len); }

 private:
  // ---- UserCallbacks: guest memory access (little endian, may be unaligned) ----
  template <typename T>
  T rd(uint32_t addr) {
    T v{};
    if (!mem_.read(addr, &v, sizeof v)) {
      raise_fault("guest read of unmapped memory", addr);
      return 0;
    }
    return v;
  }
  template <typename T>
  void wr(uint32_t addr, T v) {
    if (!mem_.write(addr, &v, sizeof v)) raise_fault("guest write to unmapped memory", addr);
  }
  std::uint8_t MemoryRead8(uint32_t a) override { return rd<uint8_t>(a); }
  std::uint16_t MemoryRead16(uint32_t a) override { return rd<uint16_t>(a); }
  std::uint32_t MemoryRead32(uint32_t a) override { return rd<uint32_t>(a); }
  std::uint64_t MemoryRead64(uint32_t a) override { return rd<uint64_t>(a); }
  void MemoryWrite8(uint32_t a, std::uint8_t v) override { wr(a, v); }
  void MemoryWrite16(uint32_t a, std::uint16_t v) override { wr(a, v); }
  void MemoryWrite32(uint32_t a, std::uint32_t v) override { wr(a, v); }
  void MemoryWrite64(uint32_t a, std::uint64_t v) override { wr(a, v); }

  void InterpreterFallback(uint32_t pc, size_t) override {
    raise_fault("interpreter fallback requested (unsupported instruction)", pc);
  }
  void CallSVC(std::uint32_t swi) override { dispatch_svc(swi); }
  void ExceptionRaised(uint32_t pc, Exception e) override {
    char buf[96];
    std::snprintf(buf, sizeof buf, "CPU exception %d at pc=0x%08x", static_cast<int>(e), pc);
    raise_fault(buf, pc);
  }
  void AddTicks(std::uint64_t) override {}
  std::uint64_t GetTicksRemaining() override { return 1ull << 40; }

  std::shared_ptr<Cp15> cp15_;
  std::unique_ptr<Dynarmic::A32::Jit> jit_;
  FaultInfo fault_;
  bool fault_set_ = false;
  bool halt_requested_ = false;
};

}  // namespace

std::unique_ptr<CpuBackend> make_dynarmic_backend(GuestMemory& mem) {
  return std::make_unique<DynarmicBackend>(mem);
}

}  // namespace bridge
