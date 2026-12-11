/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_KERNEL_WINDOW_H
#define OUR_OS_KERNEL_WINDOW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../drivers/video.h"

#define WINDOW_MAX 8u
#define WINDOW_TITLE_BAR_HEIGHT 24u
#define WINDOW_BORDER_WIDTH 2u

/* Couleurs du thème. */
#define COLOR_WINDOW_BG 0x00F0F0F0u
#define COLOR_WINDOW_BORDER 0x00808080u
#define COLOR_TITLE_BAR_ACTIVE 0x004466CCu
#define COLOR_TITLE_BAR_INACTIVE 0x008080A0u
#define COLOR_TITLE_TEXT 0x00FFFFFFu
#define COLOR_CLOSE_BUTTON 0x00FF4444u

struct window {
    uint64_t id;
    bool active;
    bool visible;
    uint64_t x, y;           /* Position en haut à gauche. */
    uint64_t w, h;           /* Taille. */
    char title[32];
    uint8_t *buffer;         /* Buffer de rendu (alloué). */
    bool needs_redraw;
};

/* Crée une nouvelle fenêtre. Retourne son ID ou 0 en cas d'échec. */
uint64_t window_create(uint64_t x, uint64_t y, uint64_t w, uint64_t h,
                       const char *title);

/* Détruit une fenêtre. */
void window_destroy(uint64_t id);

/* Définit une fenêtre comme active (au premier plan). */
void window_set_active(uint64_t id);

/* Ferme une fenêtre (bouton X). */
void window_close(uint64_t id);

/* Dessine toutes les fenêtres sur le framebuffer. */
void window_render_all(void);

/* Gère un clic souris sur une fenêtre. Retourne vrai si géré. */
bool window_handle_click(uint64_t x, uint64_t y, uint8_t buttons);

/* Retourne le nombre de fenêtres. */
uint32_t window_get_count(void);

/* Retourne un pointeur sur la fenêtre d'ID donné. */
struct window *window_get(uint64_t id);

/* Dessine le curseur souris. */
void window_draw_cursor(int32_t x, int32_t y);

/* Initialisation du système de fenêtres. */
void window_system_init(void);
bool window_system_is_initialized(void);

#endif
