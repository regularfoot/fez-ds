.syntax unified
.arm
.section .start, "ax"
#ifndef ARM7
  @ Reserve the usual 2 KiB homebrew prefix before the ARM9 entry point.
  .fill 512,4,0xe7ffdeff
#endif
.global _start
_start:
#ifdef ARM7
  msr cpsr_c, #0xd3
  ldr sp, =0x0380fec0
#else
  @ Standard homebrew ARM9 entry. TWiLight Menu++ uses these operations
  @ to detect the native SD path and default to direct TWL boot.
  mov r0, #0x04000000
  str r0, [r0, #0x208]
  mov r0, #0x13
  msr cpsr_fc, r0
#endif
  msr cpsr_c, #0xdf
  mov r2, #0
#ifdef ARM7
  ldr r0, =0x04000208
  str r2, [r0]
  ldr sp, =0x0380fd00
  ldr r0, =0x023e4000
  add r1, r0, #0x100
0:
  str r2, [r0], #4
  cmp r0, r1
  blo 0b
#else
  @ Take both displays away from the loader immediately. Do this before
  @ setting up caches, clearing RAM, reading a card or waiting for VBlank.
  ldr r0, =0x04000000
  ldr r1, =0x8203
  add r3, r0, #0x300
  strh r1, [r3, #4]
  add r3, r0, #0x1000
  ldr r1, =0x8010
  strh r1, [r3, #0x6c]
  strh r1, [r0, #0x6c]
  mov r1, #0x10000
  str r1, [r3]
  str r1, [r0]
  ldr sp, =0x023e0000
  @ Cache the game and TWL workspace. Use write-through so DMA and the
  @ second processor always see the latest pixels and save records.
  mrc p15, 0, r0, c1, c0, 0
  bic r0, r0, #0x1000
  bic r0, r0, #13
  mcr p15, 0, r0, c1, c0, 0
  mcr p15, 0, r2, c7, c7, 0
  mov r1, #0x3f
  mcr p15, 0, r1, c6, c0, 0
  ldr r1, =0x0200002b
  mcr p15, 0, r1, c6, c1, 0
  @ The shared mailbox, sound channels and handoff table stay uncached.
  ldr r1, =0x023e0021
  mcr p15, 0, r1, c6, c2, 0
#ifdef FEZ_DS_MEDIA
  @ DS graphics and caches are confined to 4 MiB even on TWL.
  mcr p15, 0, r2, c6, c3, 0
  mcr p15, 0, r2, c6, c4, 0
#else
  @ Two extended 4 MiB regions. The program checks SCFG_EXT
  @ and its own ARM9i marker before using either of them.
  ldr r1, =0x0240002b
  mcr p15, 0, r1, c6, c3, 0
  ldr r1, =0x0280002b
  mcr p15, 0, r1, c6, c4, 0
#endif
  mcr p15, 0, r2, c6, c5, 0
  mcr p15, 0, r2, c6, c6, 0
  mcr p15, 0, r2, c6, c7, 0
  ldr r1, =0x33333
  mcr p15, 0, r1, c5, c0, 2
  mcr p15, 0, r1, c5, c0, 3
#ifdef FEZ_DS_MEDIA
  mov r1, #2
#else
  mov r1, #26
#endif
  mcr p15, 0, r1, c2, c0, 0
  mcr p15, 0, r1, c2, c0, 1
  mcr p15, 0, r2, c3, c0, 0
  orr r0, r0, #0x1000
  orr r0, r0, #5
  mcr p15, 0, r0, c1, c0, 0
  nop
  nop
#endif
  ldr r0, =zero_start
  ldr r1, =zero_end
1:
  cmp r0, r1
  strlo r2, [r0], #4
  blo 1b
#ifdef ARM7
  b service
#else
  b play
#endif
