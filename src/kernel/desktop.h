/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_KERNEL_DESKTOP_H
#define OUR_OS_KERNEL_DESKTOP_H

#include <stdbool.h>
#include <stdint.h>

/* Initialise le bureau (fond d'écran, icônes). */
bool desktop_init(void);

/* Dessine le bureau (appelé avant window_render_all). */
void desktop_render(void);

/* Gère un clic sur le bureau (pas sur une fenêtre). */
void desktop_handle_click(uint64_t x, uint64_t y);

#endif
