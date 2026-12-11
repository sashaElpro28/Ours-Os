/* SPDX-License-Identifier: GPL-2.0-only */

#include "isr.h"
#include "exceptions.h"
#include "pic.h"
#include "serial.h"
#include "cpu.h"
#include "usermode.h"

#include <stdint.h>

/* Compteur de ticks du timer PIT. */
static volatile uint64_t system_ticks = 0u;

/* Table des gestionnaires d'IRQ (index 0-15 = IRQ 32-47). */
extern void *isr_irq_stub_table[16];
extern void *isr_syscall_stub;

static void (*irq_handlers[16])(uint8_t irq) = { 0 };

/* Appelé depuis les stubs assembleur pour chaque IRQ. */
void isr_irq_handler(uint8_t irq) {
    if (irq >= IRQ_BASE && irq < IRQ_BASE + 16u) {
        uint8_t index = (uint8_t)(irq - IRQ_BASE);

        /* Timer PIT (IRQ 0). */
        if (index == IRQ_TIMER) {
            ++system_ticks;
        }

        /* Appelle le handler enregistré s'il y en a un. */
        if (irq_handlers[index] != 0) {
            irq_handlers[index](irq);
        }

        pic_eoi(index);
    }
}

/*
 * Appelé depuis le stub assembleur pour int 0x80.
 *
 * Arguments passés via la pile (voir isr_asm.S) :
 *   regs[0] = rax  (numéro, écrasé par la valeur de retour)
 *   regs[1] = rcx
 *   regs[2] = rdx
 *   regs[3] = rsi  (arg1)
 *   regs[4] = rdi  (arg2)
 *   regs[5] = r8   (arg3)
 *   regs[6] = r9   (arg4)
 *   regs[7] = r10  (arg5)
 *   regs[8] = r11  (arg6)
 *
 * La valeur de retour doit être écrite dans regs[0].
 */
void isr_syscall_handler(uint8_t num, uint64_t *regs) {
    if (regs == 0) {
        return;
    }

    uint64_t ret = 0u;

    switch (num) {
        case SYSCALL_WRITE: {
            /* arg1 = adresse de la chaîne, arg2 = longueur. */
            const char *text = (const char *)(uintptr_t)regs[3];
            uint64_t length = regs[4];
            serial_write_n(text, length);
            ret = length;
            break;
        }

        case SYSCALL_EXIT:
            /* Arrêt du système pour l'instant. */
            ret = regs[3];
            cpu_disable_interrupts();
            for (;;) {
                cpu_halt();
            }
            break;

        case SYSCALL_GET_TICK:
            ret = system_ticks;
            break;

        case SYSCALL_CLEAR_SCREEN:
            /* Placeholder pour le pilote vidéo (graphisme). */
            ret = 0u;
            break;

        case SYSCALL_ENTER_USER: {
            /* arg1 = entry_point (rsi), arg2 = user_stack (rdi). */
            void *entry = (void *)(uintptr_t)regs[3];
            uint64_t ustack = regs[4];
            if (entry != 0 && ustack != 0u) {
                /* Bascule en mode utilisateur (ne retourne pas). */
                enter_user_mode(entry, ustack);
            }
            ret = 0u;
            break;
        }

        default:
            ret = 0u;
            break;
    }

    regs[0] = ret;
}

bool isr_install_irq_handlers(void) {
    uint16_t code_selector;
    __asm__ volatile ("mov %%cs, %0" : "=r"(code_selector));

    for (uint8_t i = 0; i < 16u; ++i) {
        uint8_t vector = (uint8_t)(IRQ_BASE + i);
        idt_set_gate(vector, isr_irq_stub_table[i]);
    }

    idt_reload();
    return true;
}

bool isr_install_syscall_handler(void) {
    idt_set_gate((uint8_t)SYSCALL_INTERRUPT, isr_syscall_stub);
    idt_reload();
    return true;
}

/* Enregistre un handler pour une IRQ donnée. */
void isr_register_irq(uint8_t irq, void (*handler)(uint8_t)) {
    if (irq >= IRQ_BASE && irq < IRQ_BASE + 16u) {
        irq_handlers[irq - IRQ_BASE] = handler;
    }
}

/* Retourne le nombre de ticks écoulés depuis le démarrage. */
uint64_t isr_get_ticks(void) {
    return system_ticks;
}
