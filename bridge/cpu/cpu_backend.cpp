#include "cpu/cpu_backend.h"

#include <vector>

#include "mem/guest_memory.h"

namespace bridge {

void CpuBackend::dispatch_svc(uint32_t imm) {
  if (imm == kExitSvc) {
    halt();
    return;
  }
  if (svc_handler_) {
    svc_handler_(*this, imm);
  } else {
    raise_fault("SVC with no handler installed", imm);
  }
}

uint32_t CpuBackend::call(uint32_t addr, std::initializer_list<uint32_t> args, uint32_t sp) {
  std::vector<uint32_t> a(args);
  const uint32_t nstack = a.size() > 4 ? static_cast<uint32_t>(a.size() - 4) : 0;
  sp &= ~7u;
  sp -= (nstack * 4 + 7) & ~7u;  // keep 8-byte alignment
  for (int i = 0; i < 4; ++i) set_reg(R0 + i, i < (int)a.size() ? a[i] : 0);
  for (uint32_t i = 0; i < nstack; ++i) {
    if (!mem_.write(sp + i * 4, &a[4 + i], 4)) throw std::runtime_error("call(): stack not mapped");
  }
  set_reg(SP, sp);
  set_reg(LR, exit_stub_);
  uint32_t cpsr_v = cpsr();
  if (addr & 1) cpsr_v |= kCpsrThumb; else cpsr_v &= ~kCpsrThumb;
  set_cpsr(cpsr_v);
  set_reg(PC, addr & ~1u);
  clear_fault();
  if (run() == StopReason::Fault) throw GuestFault(fault());
  return reg(R0);
}

}  // namespace bridge
