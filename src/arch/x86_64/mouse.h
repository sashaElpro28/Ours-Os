/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_ARCH_X86_64_MOUSE_H
#define OUR_OS_ARCH_X86_64_MOUSE_H

#include <stdbool.h>
#include <stdint.h>

struct mouse_event {
    int8_t dx;      /* Déplacement X */
    int8_t dy;      /* Déplacement Y */
    int8_t dz;      /* Déplacement Z (molette) */
    uint8_t buttons; /* État des boutons (bit 0 = gauche, 1 = droit, 2 = milieu) */
};

/* Initialise la souris PS/2. */
bool mouse_init(void);

/* Lit un événement souris (retourne false si aucun en attente). */
bool mouse_read(struct mouse_event *event);

/* Vérifie si un événement souris est disponible. */
bool mouse_has_event(void);

/* Position actuelle du curseur (gérée par le gestionnaire de fenêtres). */
extern int32_t cursor_x;
extern int32_t cursor_y;

#endif
