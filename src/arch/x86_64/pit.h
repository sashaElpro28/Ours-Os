/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_ARCH_X86_64_PIT_H
#define OUR_OS_ARCH_X86_64_PIT_H

#include <stdbool.h>
#include <stdint.h>

/* Initialise le PIT 8253/8254 pour générer une IRQ à la fréquence demandée (Hz). */
bool pit_init(uint32_t frequency_hz);

/* Désactive le timer PIT. */
void pit_shutdown(void);

/* Retourne le nombre de ticks écoulés. */
uint64_t pit_get_ticks(void);

#endif
