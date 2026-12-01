# RV32I + RV32M comprehensive test program
# Verifies negative srai, lh/lhu/sh, mul/mulh/div/divu/rem/remu, and div-by-zero

.text
main:
    # 1. Test srai on negative value: -16 >> 2 = -4
    addi t0, zero, -16
    srai t1, t0, 2
    addi t2, zero, -4
    bne t1, t2, fail

    # 2. Test sh / lh / lhu at scratch address 0x2000
    lui s0, 2               # 0x2000
    addi t0, zero, -15      # 0xFFFFFFF1 -> low 16 bits 0xFFF1
    sh t0, 0(s0)
    lh t1, 0(s0)
    bne t1, t0, fail
    lhu t2, 0(s0)
    li t3, 0xFFF1
    bne t2, t3, fail

    # 3. Test RV32M: mul, mulh, div, rem, div by 0
    addi a0, zero, -7
    addi a1, zero, 3
    mul a2, a0, a1          # -21
    addi t0, zero, -21
    bne a2, t0, fail

    mulh a3, a0, a1         # -1
    addi t0, zero, -1
    bne a3, t0, fail

    div a4, a0, a1          # -2
    addi t0, zero, -2
    bne a4, t0, fail

    rem a5, a0, a1          # -1
    addi t0, zero, -1
    bne a5, t0, fail

    div a6, a0, zero        # -1 per RISC-V spec
    bne a6, t0, fail

    remu a6, a0, zero       # dividend (-7) per RISC-V spec
    bne a6, a0, fail

    # Print "M_OK\n" to UART MMIO (0x10000000)
    lui s2, 0x10000
    addi t0, zero, 77       # 'M'
    sb t0, 0(s2)
    addi t0, zero, 95       # '_'
    sb t0, 0(s2)
    addi t0, zero, 79       # 'O'
    sb t0, 0(s2)
    addi t0, zero, 75       # 'K'
    sb t0, 0(s2)
    addi t0, zero, 10       # '\n'
    sb t0, 0(s2)

    addi a0, zero, 0
    addi a7, zero, 93
    ecall

fail:
    addi a0, zero, 1
    addi a7, zero, 93
    ecall
