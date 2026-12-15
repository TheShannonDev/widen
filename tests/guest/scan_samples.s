@ One instruction of each family, once in ARM and once in Thumb-2. Used by the scan_insns self-test.
@ Expected counts per function: VFP 2, NEON 2, ATOMIC 3, COPROCESSOR 2, SVC 1, CRYPTO 15, CRC 5, V8_OTHER 1,
@ DIV 1, BARRIER 1, BASE 2 (add, bx).
  .syntax unified
  .arch armv8-a
  .fpu crypto-neon-fp-armv8

  .arm
  .globl arm_fn
  .type arm_fn, %function
arm_fn:
  vadd.f32 s0, s1, s2
  vldr d0, [r0]
  vadd.i32 q0, q1, q2
  vld1.8 {d0}, [r0]
  ldrex r1, [r0]
  strex r2, r1, [r0]
  clrex
  mrc p15, 0, r0, c13, c0, 3
  mrc p15, 0, r0, c9, c13, 0
  svc #0
  aese.8 q0, q1
  aesd.8 q0, q1
  aesmc.8 q0, q1
  aesimc.8 q0, q1
  sha1c.32 q0, q1, q2
  sha1p.32 q0, q1, q2
  sha1m.32 q0, q1, q2
  sha1h.32 q0, q1
  sha1su0.32 q0, q1, q2
  sha1su1.32 q0, q1
  sha256h.32 q0, q1, q2
  sha256h2.32 q0, q1, q2
  sha256su0.32 q0, q1
  sha256su1.32 q0, q1, q2
  vmull.p64 q0, d1, d2
  crc32b r0, r1, r2
  crc32h r0, r1, r2
  crc32cb r0, r1, r2
  crc32cw r0, r1, r2
  crc32w r0, r1, r2
  lda r0, [r1]
  sdiv r0, r1, r2
  dmb ish
  add r0, r0, r1
  bx lr
  .size arm_fn, .-arm_fn

  .thumb
  .thumb_func
  .globl thumb_fn
  .type thumb_fn, %function
thumb_fn:
  vadd.f32 s0, s1, s2
  vldr d0, [r0]
  vadd.i32 q0, q1, q2
  vld1.8 {d0}, [r0]
  ldrex r1, [r0]
  strex r2, r1, [r0]
  clrex
  mrc p15, 0, r0, c13, c0, 3
  mrc p15, 0, r0, c9, c13, 0
  svc #0
  aese.8 q0, q1
  aesd.8 q0, q1
  aesmc.8 q0, q1
  aesimc.8 q0, q1
  sha1c.32 q0, q1, q2
  sha1p.32 q0, q1, q2
  sha1m.32 q0, q1, q2
  sha1h.32 q0, q1
  sha1su0.32 q0, q1, q2
  sha1su1.32 q0, q1
  sha256h.32 q0, q1, q2
  sha256h2.32 q0, q1, q2
  sha256su0.32 q0, q1
  sha256su1.32 q0, q1, q2
  vmull.p64 q0, d1, d2
  crc32b r0, r1, r2
  crc32h r0, r1, r2
  crc32cb r0, r1, r2
  crc32cw r0, r1, r2
  crc32w r0, r1, r2
  lda r0, [r1]
  sdiv r0, r1, r2
  dmb ish
  add r0, r0, r1
  bx lr
  .size thumb_fn, .-thumb_fn
