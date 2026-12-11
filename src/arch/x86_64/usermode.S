/* SPDX-License-Identifier: GPL-2.0-only */

.section .text, "ax"

/*
 * Passe en mode utilisateur (anneau 3) en utilisant iretq.
 *
 * Appel C : void enter_user_mode(void *entry_point, uint64_t user_stack);
 *
 * La pile utilisateur doit être alignée sur 16 octets.
 * Après iretq, le CPU est en mode anneau 3 avec CS=0x1B (user code, DPL=3)
 * et SS=0x23 (user data, DPL=3).
 */

.global enter_user_mode
.type enter_user_mode, @function
enter_user_mode:
    /* %rdi = entry_point, %rsi = user_stack */

    /* Construire le frame iretq sur la pile actuelle (anneau 0).
       L'ordre doit être (de bas en haut) :
       SS, RSP, RFLAGS, CS, RIP
    */

    /* Sauvegarde des registres volatils. */
    pushq %rax
    pushq %rcx
    pushq %rdx
    pushq %rbx
    pushq %rbp
    pushq %rsi
    pushq %rdi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15

    /* Push SS utilisateur (0x23). */
    pushq $0x23

    /* Push RSP utilisateur (%rsi). */
    pushq %rsi

    /* Push RFLAGS avec IF=1 (interruptions activées). */
    pushfq
    popq %rax
    orq $0x200, %rax           /* Activer le bit IF. */
    pushq %rax

    /* Push CS utilisateur (0x1B, DPL=3). */
    pushq $0x1B

    /* Push RIP = entry_point (%rdi). */
    pushq %rdi

    /* Restaure les registres (ils seront ignorés par iretq car on saute
       directement en mode utilisateur). */
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rdi
    popq %rsi
    popq %rbp
    popq %rbx
    popq %rdx
    popq %rcx
    popq %rax

    /* iretq : retire SS, RSP, RFLAGS, CS, RIP de la pile et saute en
       mode utilisateur. */
    iretq

.size enter_user_mode, . - enter_user_mode
