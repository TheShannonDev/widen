#include "hle/tls_shims.h"

namespace bridge {

void register_tls_shims(TrapTable& traps, const TlsRegistry& tls, GuestMemory& mem) {
  // void *__tls_get_addr(tls_index *ti)  with ti = { module id, offset }
  traps.register_shim("__tls_get_addr", [&tls, &mem](CpuBackend& c) {
    uint32_t ti[2];
    if (!mem.read(c.reg(R0), ti, sizeof ti)) {
      c.raise_fault("__tls_get_addr: bad tls_index pointer", c.reg(R0));
      return;
    }
    c.set_reg(R0, tls.address(c.thread_pointer(), ti[0], ti[1]));
  });
  traps.register_shim("__aeabi_read_tp", [](CpuBackend& c) { c.set_reg(R0, c.thread_pointer()); });
}

}  // namespace bridge
