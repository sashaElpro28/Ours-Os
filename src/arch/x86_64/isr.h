/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_ARCH_X86_64_ISR_H
#define OUR_OS_ARCH_X86_64_ISR_H

#include <stdbool.h>
#include <stdint.h>

/* Installe les gestionnaires d'interruptions matérielles (IRQ 0-15)
   et de l'appel système (int 0x80) dans l'IDT. */
bool isr_install_irq_handlers(void);

/* Installe le gestionnaire d'appel système sur int 0x80. */
bool isr_install_syscall_handler(void);

/* Enregistre un handler pour une IRQ donnée. */
void isr_register_irq(uint8_t irq, void (*handler)(uint8_t));

/* Retourne le nombre de ticks écoulés depuis le démarrage. */
uint64_t isr_get_ticks(void);

/* Numéros d'IRQ remappées (PIC offset = 32). */
#define IRQ_BASE 32u
#define IRQ_TIMER 0u   /* 32 */
#define IRQ_KEYBOARD 1u /* 33 */
#define IRQ_CASCADE 2u  /* 34 */
#define IRQ_COM2 3u     /* 35 */
#define IRQ_COM1 4u     /* 36 */
#define IRQ_LPT2 5u     /* 37 */
#define IRQ_FLOPPY 6u   /* 38 */
#define IRQ_LPT1 7u     /* 39 */
#define IRQ_CMOS 8u     /* 40 */
#define IRQ_FREE1 9u    /* 41 */
#define IRQ_FREE2 10u   /* 42 */
#define IRQ_FREE3 11u   /* 43 */
#define IRQ_MOUSE 12u   /* 44 */
#define IRQ_FPU 13u     /* 45 */
#define IRQ_ATA_PRIMARY 14u /* 46 */
#define IRQ_ATA_SECONDARY 15u /* 47 */

/* Appel système via int 0x80. */
#define SYSCALL_INTERRUPT 0x80u

/* Numéros d'appels système. */
#define SYSCALL_WRITE 1u
#define SYSCALL_EXIT 2u
#define SYSCALL_GET_TICK 3u
#define SYSCALL_CLEAR_SCREEN 4u
#define SYSCALL_ENTER_USER 5u

#endif
