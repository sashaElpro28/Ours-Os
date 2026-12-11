/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_ARCH_X86_64_GDT_H
#define OUR_OS_ARCH_X86_64_GDT_H

#include <stdbool.h>
#include <stdint.h>

/* Sélecteurs de segment. */
#define GDT_NULL           0x00u
#define GDT_KERNEL_CODE    0x08u
#define GDT_KERNEL_DATA    0x10u
#define GDT_USER_CODE      0x18u
#define GDT_USER_DATA      0x20u
#define GDT_TSS            0x28u

#define GDT_ENTRIES 6u

/* Initialise le GDT avec segments noyau et utilisateur. */
bool gdt_init(void);

/* Charge le TSS pour la gestion des piles lors des interruptions utilisateur. */
bool gdt_load_tss(uint16_t tss_selector, uint16_t rsp0, uint16_t rsp1, uint16_t rsp2);

/* Retourne vrai si nous sommes actuellement en mode utilisateur (anneau 3). */
bool gdt_is_user_mode(void);

#endif
