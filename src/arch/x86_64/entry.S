/* SPDX-License-Identifier: GPL-2.0-only */

.section .text.boot, "ax"
.global _start
.type _start, @function
_start:
    cli
    andq $-16, %rsp
    call kernel_main
1:
    cli
    hlt
    jmp 1b
.size _start, . - _start
