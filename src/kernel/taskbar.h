/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_KERNEL_TASKBAR_H
#define OUR_OS_KERNEL_TASKBAR_H

#include <stdbool.h>
#include <stdint.h>

/* Initialise la barre des tâches. */
void taskbar_init(void);

/* Dessine la barre des tâches en bas de l'écran. */
void taskbar_render(void);

/* Gère un clic sur la barre des tâches. */
bool taskbar_handle_click(uint64_t x, uint64_t y);

#endif
