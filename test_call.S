  .text
  .globl add
add:
  addi sp, sp, -512
  sw ra, 508(sp)
  sw a0, 132(sp)
  sw a1, 136(sp)
  lw t0, 132(sp)
  sw t0, 140(sp)
  lw t1, 136(sp)
  sw t1, 144(sp)
  lw t2, 140(sp)
  lw t3, 144(sp)
  sw t2, 72(sp)
  sw t3, 76(sp)
  lw t4, 72(sp)
  lw t5, 76(sp)
  add t6, t4, t5
  mv a0, t6
  lw ra, 508(sp)
  addi sp, sp, 512
  ret
  lw ra, 508(sp)
  addi sp, sp, 512
  .globl main
main:
  addi sp, sp, -512
  sw ra, 508(sp)
  li t0, 1
  sw t0, 132(sp)
  lw t1, 132(sp)
  sw t1, 32(sp)
  li t2, 2
  sw t2, 36(sp)
  lw a0, 32(sp)
  lw a1, 36(sp)
  call add
  sw a0, 136(sp)
  lw t0, 136(sp)
  sw t0, 32(sp)
  li t1, 3
  sw t1, 36(sp)
  lw a0, 32(sp)
  lw a1, 36(sp)
  call add
  sw a0, 140(sp)
  lw a0, 140(sp)
  lw ra, 508(sp)
  addi sp, sp, 512
  ret
  lw ra, 508(sp)
  addi sp, sp, 512
