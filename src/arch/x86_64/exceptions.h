/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_ARCH_X86_64_EXCEPTIONS_H
#define OUR_OS_ARCH_X86_64_EXCEPTIONS_H

#include <stdbool.h>
#include <stdint.h>

bool exceptions_init(void);

/* Installe une porte d'interruption pour un vecteur donné (32-255). */
void idt_set_gate(uint32_t vector, void *handler);

/* Recharge l'IDT (lidt) après l'ajout de nouvelles portes. */
void idt_reload(void);

#endif
