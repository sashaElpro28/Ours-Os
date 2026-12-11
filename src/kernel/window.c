/* SPDX-License-Identifier: GPL-2.0-only */

#include "window.h"
#include "../drivers/video.h"
#include "../arch/x86_64/mouse.h"

#include <stdint.h>

static struct window windows[WINDOW_MAX];
static uint32_t window_count = 0u;
static uint64_t active_window_id = 0u;
static bool window_system_initialized = false;

/* Dessine un rectangle avec bordure. */
static void draw_bordered_rect(uint64_t x, uint64_t y, uint64_t w, uint64_t h,
                               uint32_t fill_color, uint32_t border_color,
                               uint32_t border_width) {
    /* Remplissage. */
    video_draw_rect(x + border_width, y + border_width,
                    w - 2 * border_width, h - 2 * border_width, fill_color);

    /* Bordure haut. */
    video_draw_rect(x, y, w, border_width, border_color);
    /* Bordure bas. */
    video_draw_rect(x, y + h - border_width, w, border_width, border_color);
    /* Bordure gauche. */
    video_draw_rect(x, y, border_width, h, border_color);
    /* Bordure droite. */
    video_draw_rect(x + w - border_width, y, border_width, h, border_color);
}

static void window_draw_title_bar(struct window *win) {
    uint32_t bar_color = win->active ? COLOR_TITLE_BAR_ACTIVE : COLOR_TITLE_BAR_INACTIVE;

    /* Barre de titre. */
    video_draw_rect(win->x, win->y, win->w, WINDOW_TITLE_BAR_HEIGHT, bar_color);

    /* Bouton de fermeture (carré rouge en haut à droite). */
    uint64_t close_x = win->x + win->w - 24u;
    uint64_t close_y = win->y + 4u;
    video_draw_rect(close_x, close_y, 16u, 16u, COLOR_CLOSE_BUTTON);
    /* Croix de fermeture. */
    for (uint64_t i = 0; i < 16u; ++i) {
        video_draw_char(close_x + 2u + i, close_y + 2u, 'x',
                        0x00000000u, COLOR_CLOSE_BUTTON);
    }
}

static void window_draw_content(struct window *win) {
    /* Zone de contenu sous la barre de titre. */
    uint64_t content_y = win->y + WINDOW_TITLE_BAR_HEIGHT;
    uint64_t content_h = win->h - WINDOW_TITLE_BAR_HEIGHT;
    video_draw_rect(win->x, content_y, win->w, content_h, COLOR_WINDOW_BG);

    /* Texte "Bienvenue" dans la fenêtre. */
    if (win->w > 100u && content_h > 40u) {
        video_draw_string(win->x + 20u, content_y + 20u, win->title,
                          0x00000000u, COLOR_WINDOW_BG);
        video_draw_string(win->x + 20u, content_y + 40u,
                          "Fenetre OurOS - Cliquez pour activer",
                          0x00404040u, COLOR_WINDOW_BG);
    }
}

void window_render_all(void) {
    if (!window_system_initialized) {
        return;
    }

    /* Dessine les fenêtres de bas en haut (active en dernier pour être au premier plan). */
    for (uint32_t i = 0; i < window_count; ++i) {
        struct window *win = &windows[i];
        if (!win->visible || win->id == active_window_id) {
            continue;
        }
        draw_bordered_rect(win->x, win->y, win->w, win->h,
                           COLOR_WINDOW_BG, COLOR_WINDOW_BORDER, WINDOW_BORDER_WIDTH);
        window_draw_title_bar(win);
        window_draw_content(win);
    }

    /* Dessine la fenêtre active en dernier (au premier plan). */
    if (active_window_id != 0u) {
        struct window *active = window_get(active_window_id);
        if (active && active->visible) {
            draw_bordered_rect(active->x, active->y, active->w, active->h,
                               COLOR_WINDOW_BG, COLOR_WINDOW_BORDER, WINDOW_BORDER_WIDTH);
            window_draw_title_bar(active);
            window_draw_content(active);
        }
    }

    /* Curseur souris en dernier (toujours visible). */
    window_draw_cursor(cursor_x, cursor_y);
}

static bool point_in_window(struct window *win, uint64_t x, uint64_t y) {
    return x >= win->x && x < win->x + win->w &&
           y >= win->y && y < win->y + win->h;
}

static bool point_in_close_button(struct window *win, uint64_t x, uint64_t y) {
    uint64_t close_x = win->x + win->w - 24u;
    uint64_t close_y = win->y + 4u;
    return x >= close_x && x < close_x + 16u &&
           y >= close_y && y < close_y + 16u;
}

bool window_handle_click(uint64_t x, uint64_t y, uint8_t buttons) {
    (void)buttons;

    /* Vérifie si le clic est sur un bouton de fermeture. */
    for (uint32_t i = 0; i < window_count; ++i) {
        struct window *win = &windows[i];
        if (!win->visible) {
            continue;
        }
        if (point_in_close_button(win, x, y)) {
            window_close(win->id);
            return true;
        }
    }

    /* Vérifie si le clic est sur une fenêtre (pour l'activer). */
    /* Recherche de haut en bas. */
    for (int32_t i = (int32_t)window_count - 1; i >= 0; --i) {
        struct window *win = &windows[i];
        if (!win->visible) {
            continue;
        }
        if (point_in_window(win, x, y)) {
            if (win->id != active_window_id) {
                window_set_active(win->id);
            }
            return true;
        }
    }

    return false;
}

void window_set_active(uint64_t id) {
    if (id >= WINDOW_MAX || !windows[id - 1u].visible) {
        return;
    }
    active_window_id = id;
    for (uint32_t i = 0; i < window_count; ++i) {
        windows[i].active = (windows[i].id == id);
    }
}

void window_close(uint64_t id) {
    if (id == 0u || id > WINDOW_MAX) {
        return;
    }
    struct window *win = &windows[id - 1u];
    if (!win->visible) {
        return;
    }
    win->visible = false;
    win->active = false;
    if (active_window_id == id) {
        active_window_id = 0u;
        /* Active la prochaine fenêtre visible. */
        for (uint32_t i = 0; i < window_count; ++i) {
            if (windows[i].visible) {
                window_set_active(windows[i].id);
                break;
            }
        }
    }
}

uint64_t window_create(uint64_t x, uint64_t y, uint64_t w, uint64_t h,
                       const char *title) {
    if (window_count >= WINDOW_MAX || title == 0) {
        return 0u;
    }

    /* Trouve un slot libre. */
    uint64_t id = 0u;
    for (uint64_t i = 1u; i <= WINDOW_MAX; ++i) {
        bool used = false;
        for (uint32_t j = 0; j < window_count; ++j) {
            if (windows[j].id == i) {
                used = true;
                break;
            }
        }
        if (!used) {
            id = i;
            break;
        }
    }
    if (id == 0u) {
        return 0u;
    }

    struct window *win = &windows[id - 1u];
    win->id = id;
    win->active = false;
    win->visible = true;
    win->x = x;
    win->y = y;
    win->w = w;
    win->h = h;
    win->needs_redraw = true;

    /* Copie le titre. */
    uint32_t len = 0u;
    while (title[len] != '\0' && len < 31u) {
        win->title[len] = title[len];
        ++len;
    }
    win->title[len] = '\0';

    window_count++;
    window_set_active(id);
    return id;
}

void window_destroy(uint64_t id) {
    if (id == 0u || id > WINDOW_MAX) {
        return;
    }
    struct window *win = &windows[id - 1u];
    if (!win->visible) {
        return;
    }
    win->visible = false;
    win->active = false;
    if (active_window_id == id) {
        active_window_id = 0u;
    }
}

uint32_t window_get_count(void) {
    return window_count;
}

struct window *window_get(uint64_t id) {
    if (id == 0u || id > WINDOW_MAX || !windows[id - 1u].visible) {
        return 0;
    }
    return &windows[id - 1u];
}

/* Dessine un curseur souris simple (flèche). */
void window_draw_cursor(int32_t x, int32_t y) {
    if (!window_system_initialized) {
        return;
    }

    /* Forme de flèche simple. */
    static const int8_t arrow[16][16] = {
        {1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {1,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {1,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0},
        {1,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0},
        {1,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0},
        {1,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0},
        {1,1,1,1,1,1,1,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0},
    };

    /* Fond blanc, contour noir. */
    for (int32_t dy = 0; dy < 16; ++dy) {
        for (int32_t dx = 0; dx < 16; ++dx) {
            int32_t px = x + dx;
            int32_t py = y + dy;
            if (px < 0 || py < 0) continue;

            if (arrow[dy][dx]) {
                video_put_pixel((uint64_t)px, (uint64_t)py, 0x00000000u);
            } else {
                /* Trou transparent (ne dessine pas). */
            }
        }
    }
}

bool window_system_is_initialized(void) {
    return window_system_initialized;
}

void window_system_init(void) {
    for (uint32_t i = 0; i < WINDOW_MAX; ++i) {
        windows[i].id = 0u;
        windows[i].active = false;
        windows[i].visible = false;
        windows[i].x = 0u;
        windows[i].y = 0u;
        windows[i].w = 0u;
        windows[i].h = 0u;
        windows[i].needs_redraw = false;
        windows[i].title[0] = '\0';
        windows[i].buffer = 0;
    }
    window_count = 0u;
    active_window_id = 0u;
    window_system_initialized = true;
}
