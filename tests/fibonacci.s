# Fibonacci Generator in RISC-V RV32I
# Computes fib(7) = 13 and prints 'O', 'K', '\n' to MMIO UART at 0x10000000

main:
    addi t0, zero, 0        # fib0 = 0
    addi t1, zero, 1        # fib1 = 1
    addi t2, zero, 7        # count = 7
    addi s0, zero, 0        # i = 0

fib_loop:
    beq s0, t2, print_ok    # if i == count, exit
    add a6, t0, t1          # next = fib0 + fib1
    addi t0, t1, 0          # fib0 = fib1
    addi t1, a6, 0          # fib1 = next
    addi s0, s0, 1          # i++
    beq zero, zero, fib_loop

print_ok:
    lui s2, 0x10000         # UART address = 0x10000000
    addi a7, zero, 79       # ASCII 'O'
    sb a7, 0(s2)            # write 'O' to UART
    addi a7, zero, 75       # ASCII 'K'
    sb a7, 0(s2)            # write 'K' to UART
    addi a7, zero, 10       # ASCII '\n'
    sb a7, 0(s2)            # write '\n' to UART

exit:
    ecall                   # halt simulation
