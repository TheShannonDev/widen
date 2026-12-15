#!/usr/bin/env python3
"""Self-test for scan_insns: runs it on a library of known instructions and checks exact results."""
import json, subprocess, sys

exe, lib = sys.argv[1], sys.argv[2]
out = subprocess.run([exe, lib, "--json"], capture_output=True, text=True, check=True).stdout
rep = json.loads(out)
assert rep["schema"] == 1 and len(rep["libs"]) == 1
lib = rep["libs"][0]

# Two functions (ARM + Thumb), each with the same instruction mix (see tests/guest/scan_samples.s).
expected_families = {
    "BASE": 4, "VFP": 4, "NEON": 4, "ATOMIC": 6, "COPROCESSOR": 4, "SVC_DIRECT": 2,
    "ARMV8_CRYPTO": 30, "ARMV8_CRC": 10, "ARMV8_OTHER": 2, "DIV": 2, "BARRIER": 2, "UNDECODABLE": 0,
}
assert lib["families"] == expected_families, (lib["families"], expected_families)
assert lib["instructions"] == sum(expected_families.values()), lib["instructions"]
assert lib["functions"] == 2 and lib["thumb_functions"] == 1 and lib["arm_functions"] == 1

# What this dynarmic fork does not cover: SHA1 and VMULL.P64 in both modes; CRC32 only in Thumb.
sha1 = ["SHA1C", "SHA1H", "SHA1M", "SHA1P", "SHA1SU0", "SHA1SU1"]
want = {(n, m) for n in sha1 + ["VMULL.P64"] for m in ("arm", "thumb")} | {("CRC32", "thumb")}
got = {(u["name"], u["mode"]) for u in lib["unsupported_by_dynarmic"]}
assert got == want, (sorted(got - want), sorted(want - got))
assert all(u["reason"] in ("undefined", "unpredictable", "interpreter-fallback", "decode-error")
           for u in lib["unsupported_by_dynarmic"])
crc = [u for u in lib["unsupported_by_dynarmic"] if u["name"] == "CRC32"][0]
assert crc["count"] == 5 and crc["family"] == "ARMV8_CRC"

# Coprocessor: TPIDRURO read is supported by Widen, the CP15 c9 access is not.
cp = {(c["crn"], c["crm"], c["opc2"]): c for c in lib["coprocessor_accesses"]}
assert cp[(13, 0, 3)]["supported_by_widen"] is True and cp[(13, 0, 3)]["count"] == 2
assert cp[(9, 13, 0)]["supported_by_widen"] is False
assert lib["svc_direct"] == [{"imm": 0, "count": 2}]
print("scan_insns self-test: ok")
