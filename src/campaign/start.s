.syntax unified
.arm
.section .start, "ax"
.global _start
_start:
  ldr sp, =0x023e0000
  ldr r0, =zero_start
  ldr r1, =zero_end
  mov r2, #0
1:
  cmp r0, r1
  strlo r2, [r0], #4
  blo 1b
  b campaignMain
