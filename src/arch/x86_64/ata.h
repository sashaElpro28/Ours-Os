/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_ARCH_X86_64_ATA_H
#define OUR_OS_ARCH_X86_64_ATA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ATA_SECTOR_SIZE 512u

/* Lit un secteur depuis le disque ATA (disque primaire, canal 0). */
bool ata_read_sector(uint8_t drive, uint64_t lba, uint8_t *buffer);

/* Lit plusieurs secteurs consécutifs. */
bool ata_read_sectors(uint8_t drive, uint64_t lba, uint8_t count, uint8_t *buffer);

/* Initialise le contrôleur ATA. */
bool ata_init(void);

#endif
