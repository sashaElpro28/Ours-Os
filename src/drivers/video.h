/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_DRIVERS_VIDEO_H
#define OUR_OS_DRIVERS_VIDEO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "limine.h"

typedef uint32_t video_color_t;

struct video_info {
    uint64_t width;
    uint64_t height;
    uint64_t pitch;
    uint16_t bpp;
    void *framebuffer;
};

/* Initialise le pilote vidéo depuis la réponse framebuffer de Limine. */
bool video_init(const struct limine_framebuffer_response *fb_response);

/* Retourne des informations sur le framebuffer actuel. */
bool video_get_info(struct video_info *info);

/* Convertit une couleur 0x00RRGGBB vers le format natif du framebuffer. */
uint32_t video_color_native(video_color_t color);

/* Dessine un pixel à (x, y). */
void video_put_pixel(uint64_t x, uint64_t y, video_color_t color);

/* Efface tout l'écran avec une couleur. */
void video_clear(video_color_t color);

/* Dessine un rectangle rempli. */
void video_draw_rect(uint64_t x, uint64_t y, uint64_t w, uint64_t h,
                     video_color_t color);

/* Dessine un caractère 8x8. bg == 0xFFFFFFFF = transparent. */
void video_draw_char(uint64_t x, uint64_t y, char c,
                     video_color_t fg, video_color_t bg);

/* Dessine une chaîne de caractères simplifiée (police 8x8 intégrée). */
void video_draw_string(uint64_t x, uint64_t y, const char *text,
                       video_color_t fg, video_color_t bg);

/* Dessine une barre de titre. */
void video_draw_title_bar(const char *title, video_color_t fg,
                          video_color_t bg);

#endif
