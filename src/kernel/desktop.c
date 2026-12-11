/* SPDX-License-Identifier: GPL-2.0-only */

#include "desktop.h"
#include "../drivers/video.h"

#include <stdint.h>

static bool desktop_initialized = false;

/* Position des icônes sur le bureau. */
#define DESKTOP_ICON_SIZE 48u
#define DESKTOP_ICON_SPACING 72u

static void draw_icon(uint64_t x, uint64_t y, const char *label) {
    /* Fond de l'icône. */
    video_draw_rect(x, y, DESKTOP_ICON_SIZE, DESKTOP_ICON_SIZE, 0x00DDDDDDu);
    /* Bordure. */
    video_draw_rect(x, y, DESKTOP_ICON_SIZE, 2u, 0x00888888u);
    video_draw_rect(x, y + DESKTOP_ICON_SIZE - 2u, DESKTOP_ICON_SIZE, 2u, 0x00888888u);
    video_draw_rect(x, y, 2u, DESKTOP_ICON_SIZE, 0x00888888u);
    video_draw_rect(x + DESKTOP_ICON_SIZE - 2u, y, 2u, DESKTOP_ICON_SIZE, 0x00888888u);

    /* Symbole de dossier (simplifié). */
    video_draw_rect(x + 12u, y + 12u, 24u, 10u, 0x00FFCC00u);
    video_draw_rect(x + 10u, y + 22u, 28u, 4u, 0x00FFCC00u);

    /* Label sous l'icône. */
    if (label != 0) {
        video_draw_string(x + 4u, y + DESKTOP_ICON_SIZE + 2u, label,
                          0x00000000u, 0x00DDDDDDu);
    }
}

bool desktop_init(void) {
    desktop_initialized = true;
    return true;
}

void desktop_render(void) {
    if (!desktop_initialized) {
        return;
    }

    /* Fond d'écran dégradé simple (bleu foncé). */
    video_clear(0x001A1A2Eu);

    /* Ligne décorative en haut. */
    video_draw_rect(0, 0, 640u, 4u, 0x004466CCu);

    /* Icônes du bureau. */
    draw_icon(40u, 60u, "Ordinateur");
    draw_icon(40u + DESKTOP_ICON_SPACING, 60u, "Corbeille");
    draw_icon(40u, 60u + DESKTOP_ICON_SPACING, "Dossier");
    draw_icon(40u + DESKTOP_ICON_SPACING, 60u + DESKTOP_ICON_SPACING, "OurOS");

    /* Texte de bienvenue. */
    video_draw_string(40u, 300u, "Bienvenue sur OurOS x86-64", 0x00FFFFFFu, 0x00000000u);
    video_draw_string(40u, 316u, "Interface graphique avec souris et fenêtres", 0x00CCCCCCu, 0x00000000u);
}

void desktop_handle_click(uint64_t x, uint64_t y) {
    (void)x;
    (void)y;
    /* Clic sur le bureau (pas sur une fenêtre) - rien pour l'instant. */
}
