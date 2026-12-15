// HLE for thread-local storage entry points: __tls_get_addr and __aeabi_read_tp.
#pragma once
#include "elf/elf_image.h"
#include "hle/trap_table.h"

namespace bridge {
void register_tls_shims(TrapTable& traps, const TlsRegistry& tls, GuestMemory& mem);
}
