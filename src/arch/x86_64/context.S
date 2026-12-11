/* SPDX-License-Identifier: GPL-2.0-only */

.section .text, "ax"

/*
 * Sauvegarde le contexte CPU actuel dans la structure task_t pointée par %rdi,
 * puis charge le contexte de la nouvelle tâche pointée par %rsi.
 *
 * Appel C : void context_switch(task_t *old, task_t *new);
 *
 * Registres sauvés : r12-r15, rbx, rbp, rsp, rflags, rip (via la pile)
 */

.global context_switch
.type context_switch, @function
context_switch:
    /* Sauvegarde des registres préservés par l'appel (callee-saved). */
    pushq %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15

    /* Sauvegarde de RSP dans la structure de l'ancienne tâche. */
    movq %rsp, ( %rdi )        /* old->rsp = rsp */

    /* Charge la nouvelle pile. */
    movq %rsi, %rdi            /* %rdi = new (pour cohérence, non utilisé après) */
    movq ( %rsi ), %rsp        /* rsp = new->rsp */

    /* Restauration des registres de la nouvelle tâche. */
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp

    ret

.size context_switch, . - context_switch
