/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_ARCH_X86_64_KEYBOARD_H
#define OUR_OS_ARCH_X86_64_KEYBOARD_H

#include <stdbool.h>
#include <stdint.h>

/* Initialise le pilote clavier PS/2 (IRQ 1). */
bool keyboard_init(void);

/* Lit un scancode depuis le buffer (retourne 0 si aucun). */
uint8_t keyboard_read_scancode(void);

/* Vérifie si une touche est disponible. */
bool keyboard_has_scancode(void);

#endif
