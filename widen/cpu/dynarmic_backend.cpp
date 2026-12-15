// dynarmic (A32 frontend) implementation of CpuBackend.
#include <atomic>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <mutex>

#include "cpu/cpu_backend.h"
#include "dynarmic/interface/A32/a32.h"
#include "dynarmic/interface/A32/config.h"
#include "dynarmic/interface/A32/coprocessor.h"
#include "dynarmic/interface/exclusive_monitor.h"
#include "mem/guest_memory.h"

namespace widen {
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

// One process-wide exclusive monitor (ldrex/strex across guest threads). Each live CPU owns an id.
constexpr size_t kMaxCpus = 256;
Dynarmic::ExclusiveMonitor& global_monitor() {
  static Dynarmic::ExclusiveMonitor m(kMaxCpus);
  return m;
}
std::mutex g_id_mu;
bool g_id_used[kMaxCpus];
int acquire_cpu_id() {
  std::lock_guard<std::mutex> lk(g_id_mu);
  for (size_t i = 0; i < kMaxCpus; ++i)
    if (!g_id_used[i]) { g_id_used[i] = true; return static_cast<int>(i); }
  throw std::runtime_error("too many guest CPUs");
}
void release_cpu_id(int id) {
  std::lock_guard<std::mutex> lk(g_id_mu);
  g_id_used[id] = false;
  global_monitor().ClearProcessor(id);
}

class DynarmicBackend final : public CpuBackend, private Dynarmic::A32::UserCallbacks {
 public:
  explicit DynarmicBackend(GuestMemory& mem) : CpuBackend(mem) {
    Dynarmic::A32::UserConfig cfg;
    cfg.callbacks = this;
    cpu_id_ = acquire_cpu_id();
    cfg.processor_id = cpu_id_;
    cfg.global_monitor = &global_monitor();
    // Inline memory access through the page table; unmapped / page-straddling accesses fall back
    // to the callbacks below.
    cfg.page_table = reinterpret_cast<std::array<std::uint8_t*, Dynarmic::A32::UserConfig::NUM_PAGE_TABLE_ENTRIES>*>(mem.page_table());
    cfg.detect_misaligned_access_via_page_table = 8 | 16 | 32 | 64;
    cfg.only_detect_misalignment_via_page_table_on_page_boundary = true;
    cfg.enable_cycle_counting = false;
    cfg.always_little_endian = true;
    cfg.define_unpredictable_behaviour = true;
    cfg.code_cache_size = 32 * 1024 * 1024;
    cp15_ = std::make_shared<Cp15>();
    cfg.coprocessors[15] = cp15_;
    jit_ = std::make_unique<Dynarmic::A32::Jit>(cfg);
  }

  ~DynarmicBackend() override { release_cpu_id(cpu_id_); }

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
    if (!mem_.accessible(addr, sizeof v)) {
      raise_fault("guest read of unmapped memory", addr);
      return 0;
    }
    std::memcpy(&v, mem_.host(addr), sizeof v);
    return v;
  }
  template <typename T>
  void wr(uint32_t addr, T v) {
    if (!mem_.accessible(addr, sizeof v)) { raise_fault("guest write to unmapped memory", addr); return; }
    std::memcpy(mem_.host(addr), &v, sizeof v);
  }
  // Exclusive store = compare-and-swap against the value the exclusive load observed.
  template <typename T>
  bool wr_excl(uint32_t addr, T value, T expected) {
    if (!mem_.accessible(addr, sizeof(T)) || (addr % sizeof(T))) { raise_fault("bad exclusive access", addr); return false; }
    std::atomic_ref<T> ref(*reinterpret_cast<T*>(mem_.host(addr)));
    return ref.compare_exchange_strong(expected, value);
  }
  bool MemoryWriteExclusive8(uint32_t a, std::uint8_t v, std::uint8_t e) override { return wr_excl<uint8_t>(a, v, e); }
  bool MemoryWriteExclusive16(uint32_t a, std::uint16_t v, std::uint16_t e) override { return wr_excl<uint16_t>(a, v, e); }
  bool MemoryWriteExclusive32(uint32_t a, std::uint32_t v, std::uint32_t e) override { return wr_excl<uint32_t>(a, v, e); }
  bool MemoryWriteExclusive64(uint32_t a, std::uint64_t v, std::uint64_t e) override { return wr_excl<uint64_t>(a, v, e); }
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

  int cpu_id_ = -1;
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

}  // namespace widen
