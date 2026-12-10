  .text
  .globl main
main:
  li t0, 2048
  sub sp, sp, t0
  sw ra, 2044(sp)
  li t0, 0
  sw t0, 132(sp)
  li t1, 1
  sw t1, 136(sp)
  lw t2, 132(sp)
  sw t2, 148(sp)
  li t3, 0
  sw t3, 152(sp)
  lw t4, 148(sp)
  lw t5, 152(sp)
  xor t6, t4, t5
  snez t6, t6
  sw t6, 156(sp)
  sw t2, 160(sp)
  lw a1, 156(sp)
  bnez a1, L0
  j L1
L0:
  lw t0, 136(sp)
  sw t0, 164(sp)
  li t1, 0
  sw t1, 168(sp)
  lw t2, 164(sp)
  lw t3, 168(sp)
  xor t4, t2, t3
  snez t4, t4
  sw t4, 144(sp)
  sw t4, 172(sp)
  sw t0, 176(sp)
  j L2
L1:
  li t0, 0
  sw t0, 144(sp)
  j L2
L2:
  lw t0, 144(sp)
  sw t0, 140(sp)
  lw t1, 132(sp)
  sw t1, 188(sp)
  li t2, 0
  sw t2, 192(sp)
  lw t3, 188(sp)
  lw t4, 192(sp)
  xor t5, t3, t4
  snez t5, t5
  sw t5, 196(sp)
  sw t1, 200(sp)
  sw t0, 204(sp)
  lw t6, 196(sp)
  bnez t6, L4
  j L3
L4:
  li t0, 1
  sw t0, 184(sp)
  j L5
L3:
  lw t0, 136(sp)
  sw t0, 208(sp)
  li t1, 0
  sw t1, 212(sp)
  lw t2, 208(sp)
  lw t3, 212(sp)
  xor t4, t2, t3
  snez t4, t4
  sw t4, 184(sp)
  sw t4, 216(sp)
  sw t0, 220(sp)
  j L5
L5:
  lw t0, 184(sp)
  sw t0, 180(sp)
  lw t1, 140(sp)
  sw t1, 224(sp)
  lw a0, 224(sp)
  call putint
  sw a0, 228(sp)
  li t0, 32
  sw t0, 232(sp)
  lw a0, 232(sp)
  call putch
  sw a0, 236(sp)
  lw t0, 180(sp)
  sw t0, 240(sp)
  lw a0, 240(sp)
  call putint
  sw a0, 244(sp)
  li t0, 10
  sw t0, 248(sp)
  lw a0, 248(sp)
  call putch
  sw a0, 252(sp)
  li t0, 0
  mv a0, t0
  lw ra, 2044(sp)
  li t0, 2048
  add sp, sp, t0
  ret
