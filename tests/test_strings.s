# Data section + string printing test (.data, .asciz, la, ecall a7=4)

.text
main:
    la a0, greeting
    addi a7, zero, 4        # print_string(a0)
    ecall

    la a0, banner
    addi a7, zero, 4
    ecall

    addi a0, zero, 0
    addi a7, zero, 93
    ecall

.data
greeting:
    .asciz "RISC-V RV32IM Simulator Ready!\n"
banner:
    .asciz "Data section + LA + Syscalls OK\n"
