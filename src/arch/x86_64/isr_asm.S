/* SPDX-License-Identifier: GPL-2.0-only */

.section .text, "ax"

/*
 * Stubs pour les interruptions matérielles (IRQ 32-47) et l'appel
 * système (int 0x80).
 *
 * Chaque stub :
 *   1. Sauvegarde les registres généraux sur la pile
 *   2. Place le numéro d'interruption dans %rdi
 *   3. Appelle le handler C (isr_irq_handler ou isr_syscall_handler)
 *   4. Restaure les registres
 *   5. Retourne avec iretq
 *
 * Pour les IRQ, le handler C est responsable d'envoyer l'EOI au PIC.
 */

.macro IRQ_STUB number
    .global isr_stub_\number
    .type isr_stub_\number, @function
isr_stub_\number:
    cli
    /* Sauvegarde des registres volatils (ABI System V AMD64). */
    pushq %rax
    pushq %rcx
    pushq %rdx
    pushq %rsi
    pushq %rdi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11

    /* Numéro d'interruption en premier argument. */
    movq $\number, %rdi
    call isr_irq_handler

    /* Restauration. */
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rdi
    popq %rsi
    popq %rdx
    popq %rcx
    popq %rax

    iretq
    .size isr_stub_\number, . - isr_stub_\number
.endm

/* IRQ remappées : 32 à 47. */
IRQ_STUB 32
IRQ_STUB 33
IRQ_STUB 34
IRQ_STUB 35
IRQ_STUB 36
IRQ_STUB 37
IRQ_STUB 38
IRQ_STUB 39
IRQ_STUB 40
IRQ_STUB 41
IRQ_STUB 42
IRQ_STUB 43
IRQ_STUB 44
IRQ_STUB 45
IRQ_STUB 46
IRQ_STUB 47

/*
 * Stubs pour l'appel système (int 0x80).
 * Même principe, mais passe aussi un pointeur vers les registres
 * sauvegardés pour que le handler C puisse lire les arguments.
 *
 * Ordre des registres sur la pile après les pushq :
 *   [rsp+0]  = rax (numéro d'appel)
 *   [rsp+8]  = rcx
 *   [rsp+16] = rdx
 *   [rsp+24] = rsi   (arg1)
 *   [rsp+32] = rdi   (arg2)
 *   [rsp+40] = r8    (arg3)
 *   [rsp+48] = r9    (arg4)
 *   [rsp+56] = r10   (arg5)
 *   [rsp+64] = r11   (arg6)
 */
.macro SYSCALL_STUB number
    .global isr_stub_\number
    .type isr_stub_\number, @function
isr_stub_\number:
    cli
    pushq %rax
    pushq %rcx
    pushq %rdx
    pushq %rsi
    pushq %rdi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11

    movq $\number, %rdi
    movq %rsp, %rsi
    call isr_syscall_handler

    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rdi
    popq %rsi
    popq %rdx
    popq %rcx
    popq %rax

    iretq
    .size isr_stub_\number, . - isr_stub_\number
.endm

SYSCALL_STUB 128

.section .rodata, "a"
.align 8

/* Table des adresses des stubs d'IRQ (index 0-15 = IRQ 32-47). */
.global isr_irq_stub_table
.type isr_irq_stub_table, @object
isr_irq_stub_table:
    .quad isr_stub_32, isr_stub_33, isr_stub_34, isr_stub_35
    .quad isr_stub_36, isr_stub_37, isr_stub_38, isr_stub_39
    .quad isr_stub_40, isr_stub_41, isr_stub_42, isr_stub_43
    .quad isr_stub_44, isr_stub_45, isr_stub_46, isr_stub_47
.size isr_irq_stub_table, . - isr_irq_stub_table

/* Adresse du stub de syscall. */
.global isr_syscall_stub
.type isr_syscall_stub, @object
isr_syscall_stub:
    .quad isr_stub_128
.size isr_syscall_stub, . - isr_syscall_stub
