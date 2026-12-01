# Recursive Fibonacci test: fib(10) = 55
# Exercises stack pointer (sp), ra, jal, jalr, sw, lw

.text
main:
    addi a0, zero, 10
    jal ra, fib             # a0 = fib(10) = 55

    # Print result (55) via syscall print_int (a7=1), then '\n' (a7=11)
    addi a7, zero, 1
    ecall
    addi a0, zero, 10
    addi a7, zero, 11
    ecall

    addi a0, zero, 0
    addi a7, zero, 93
    ecall

# int fib(int n)
fib:
    addi t0, zero, 2
    blt a0, t0, fib_base

    addi sp, sp, -12
    sw ra, 8(sp)
    sw a0, 4(sp)

    addi a0, a0, -1
    jal ra, fib
    sw a0, 0(sp)            # save fib(n-1)

    lw a0, 4(sp)
    addi a0, a0, -2
    jal ra, fib             # a0 = fib(n-2)

    lw t1, 0(sp)
    add a0, t1, a0          # a0 = fib(n-1) + fib(n-2)

    lw ra, 8(sp)
    addi sp, sp, 12
    ret

fib_base:
    ret
