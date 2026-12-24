#include "stack.h"

asm(R"(
    .section .text.Stack_Call, "ax"
    .global Stack_Call
    .hidden Stack_Call
    .type Stack_Call, %function
Stack_Call:
    stp x29, x30, [sp, #-32]!
    stp x18, x19, [sp, #16]
    mov x29, sp
    mov x19, sp
    mov sp, x1
    blr x0
    mov sp, x19
    ldp x18, x19, [sp, #16]
    ldp x29, x30, [sp], #32
    ret
    .size Stack_Call, . - Stack_Call
    .text
)");
