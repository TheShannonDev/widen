#include "hle/trap_table.h"

#include <cstdio>

namespace bridge {

static constexpr uint32_t kBxLr = 0xE12FFF1E;
static uint32_t svc_insn(uint32_t imm) { return 0xEF000000u | (imm & 0xFFFFFF); }

TrapTable::TrapTable(GuestMemory& mem, uint32_t base) : mem_(mem), base_(base) {
  // RWX anonymous memory: stubs are appended at runtime as imports get resolved.
  if (!mem_.map(base_, kMaxStubs * 8, kProtRead | kProtWrite | kProtExec))
    throw std::runtime_error("cannot map trap table");
  uint32_t code[2] = {svc_insn(kExitSvc), kBxLr};
  mem_.write(base_, code, sizeof code);
}

void TrapTable::register_shim(const std::string& name, Shim shim) {
  shims_[name] = std::move(shim);
  // A symbol resolved earlier as unimplemented becomes implemented.
  auto it = addr_by_name_.find(name);
  if (it != addr_by_name_.end()) entries_[(it->second - base_) / 8 - 1].implemented = true;
}

uint32_t TrapTable::resolve(const std::string& name) {
  auto it = addr_by_name_.find(name);
  if (it != addr_by_name_.end()) return it->second;
  if (entries_.size() + 1 >= kMaxStubs) throw std::runtime_error("trap table full");
  uint32_t idx = static_cast<uint32_t>(entries_.size()) + 1;
  uint32_t addr = base_ + idx * 8;
  uint32_t code[2] = {svc_insn(idx), kBxLr};
  mem_.write(addr, code, sizeof code);
  entries_.push_back({name, shims_.count(name) != 0});
  addr_by_name_[name] = addr;
  return addr;
}

std::vector<std::string> TrapTable::unimplemented() const {
  std::vector<std::string> out;
  for (auto& e : entries_)
    if (!e.implemented) out.push_back(e.name);
  return out;
}

void TrapTable::attach(CpuBackend& cpu) {
  cpu.set_exit_stub(exit_stub());
  cpu.set_svc_handler([this](CpuBackend& c, uint32_t imm) { dispatch(c, imm); });
}

void TrapTable::dispatch(CpuBackend& cpu, uint32_t imm) {
  if (imm == 0 || imm > entries_.size()) {
    cpu.raise_fault("trap: bad SVC index " + std::to_string(imm), imm);
    return;
  }
  const Entry& e = entries_[imm - 1];
  if (trace_)
    std::fprintf(stderr, "[bridge] %s(0x%x, 0x%x, 0x%x, 0x%x)\n", e.name.c_str(),
                 cpu.reg(R0), cpu.reg(R1), cpu.reg(R2), cpu.reg(R3));
  auto it = shims_.find(e.name);
  if (it == shims_.end()) {
    std::fprintf(stderr, "[bridge] unimplemented import '%s' called (lr=0x%x)\n", e.name.c_str(),
                 cpu.reg(LR));
    cpu.raise_fault("unimplemented import '" + e.name + "'", cpu.reg(LR));
    return;
  }
  it->second(cpu);
}

}  // namespace bridge
