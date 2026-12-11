/* SPDX-License-Identifier: GPL-2.0-only */

#include "taskbar.h"
#include "../drivers/video.h"
#include "window.h"

#include <stdint.h>

#define TASKBAR_HEIGHT 40u
#define TASKBAR_COLOR 0x00222244u
#define TASKBAR_BORDER 0x004466CCu
#define START_BUTTON_COLOR 0x00004488u
#define START_BUTTON_HOVER 0x000066AAu

static uint32_t tick_counter = 0u;

/* Dessine un bouton texte simple. */
static void draw_button(uint64_t x, uint64_t y, uint64_t w, uint64_t h,
                        uint32_t bg, uint32_t fg, const char *text) {
    video_draw_rect(x, y, w, h, bg);
    video_draw_rect(x, y, w, 2u, 0x00FFFFFFu);
    video_draw_rect(x, y + h - 2u, w, 2u, 0x00000000u);
    video_draw_rect(x, y, 2u, h, 0x00FFFFFFu);
    video_draw_rect(x + w - 2u, y, 2u, h, 0x00000000u);
    if (text != 0) {
        video_draw_string(x + 8u, y + (h / 2) - 4u, text, fg, 0xFFFFFFFFu);
    }
}

void taskbar_init(void) {
    tick_counter = 0u;
}

void taskbar_render(void) {
    /* Fond de la barre des tâches. */
    video_draw_rect(0, 440u, 640u, TASKBAR_HEIGHT, TASKBAR_COLOR);

    /* Ligne de séparation. */
    video_draw_rect(0, 440u, 640u, 2u, TASKBAR_BORDER);

    /* Bouton Démarrer. */
    draw_button(4u, 444u, 100u, 32u, START_BUTTON_COLOR, 0x00FFFFFFu, "Démarrer");

    /* Icônes des fenêtres ouvertes. */
    uint64_t bx = 120u;
    for (uint32_t i = 0; i < window_get_count(); ++i) {
        struct window *win = window_get(i + 1u);
        if (win && win->visible) {
            draw_button(bx, 444u, 120u, 32u,
                        (win->active ? 0x004466CCu : 0x00333344u),
                        0x00FFFFFFu, win->title);
            bx += 130u;
        }
    }

    /* Heure (simulée avec le compteur de ticks). */
    char time_text[16];
    uint32_t seconds = tick_counter / 100u;
    uint32_t minutes = seconds / 60u;
    seconds = seconds % 60u;
    time_text[0] = (char)('0' + minutes / 10u);
    time_text[1] = (char)('0' + minutes % 10u);
    time_text[2] = ':';
    time_text[3] = (char)('0' + seconds / 10u);
    time_text[4] = (char)('0' + seconds % 10u);
    time_text[5] = '\0';
    video_draw_string(560u, 450u, time_text, 0x00FFFFFFu, 0xFFFFFFFFu);

    tick_counter++;
}

bool taskbar_handle_click(uint64_t x, uint64_t y) {
    if (y < 440u || y > 480u) {
        return false;
    }

    /* Clic sur le bouton Démarrer. */
    if (x >= 4u && x < 104u && y >= 444u && y < 476u) {
        /* Ouvrir le menu Démarrer (à implémenter). */
        return true;
    }

    /* Clic sur une icône de fenêtre. */
    uint64_t bx = 120u;
    for (uint32_t i = 0; i < window_get_count(); ++i) {
        struct window *win = window_get(i + 1u);
        if (win && win->visible) {
            if (x >= bx && x < bx + 120u && y >= 444u && y < 476u) {
                window_set_active(win->id);
                return true;
            }
            bx += 130u;
        }
    }

    return false;
}
