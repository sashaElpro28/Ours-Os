/* SPDX-License-Identifier: GPL-2.0-only */

#include "ata.h"
#include "../x86_64/cpu.h"

#include <stdint.h>

#define ATA_PRIMARY_DATA     0x1F0u
#define ATA_PRIMARY_FEATURES 0x1F1u
#define ATA_PRIMARY_SECCOUNT 0x1F2u
#define ATA_PRIMARY_LBA_LOW  0x1F3u
#define ATA_PRIMARY_LBA_MID  0x1F4u
#define ATA_PRIMARY_LBA_HIGH 0x1F5u
#define ATA_PRIMARY_DRIVE    0x1F6u
#define ATA_PRIMARY_COMMAND  0x1F7u
#define ATA_PRIMARY_STATUS   0x1F7u

#define ATA_CMD_READ_SECTORS 0x20u

#define ATA_STATUS_BSY 0x80u
#define ATA_STATUS_DRQ 0x08u
#define ATA_STATUS_ERR 0x01u

static void ata_wait_nobusy(uint16_t base) {
    for (volatile uint32_t i = 0; i < 1000000u; ++i) {
        if ((cpu_in8(base + ATA_PRIMARY_STATUS - ATA_PRIMARY_DATA) & ATA_STATUS_BSY) == 0u) {
            return;
        }
    }
}

static bool ata_wait_drq(uint16_t base) {
    for (volatile uint32_t i = 0; i < 1000000u; ++i) {
        uint8_t status = cpu_in8(base + ATA_PRIMARY_STATUS - ATA_PRIMARY_DATA);
        if ((status & ATA_STATUS_DRQ) != 0u) {
            return true;
        }
        if ((status & ATA_STATUS_ERR) != 0u) {
            return false;
        }
    }
    return false;
}

bool ata_init(void) {
    /* Le contrôleur ATA est prêt par défaut sur QEMU. */
    (void)cpu_in8((uint16_t)(ATA_PRIMARY_DATA + ATA_PRIMARY_STATUS - ATA_PRIMARY_DATA));
    return true;
}

bool ata_read_sector(uint8_t drive, uint64_t lba, uint8_t *buffer) {
    return ata_read_sectors(drive, lba, 1u, buffer);
}

bool ata_read_sectors(uint8_t drive, uint64_t lba, uint8_t count, uint8_t *buffer) {
    if (buffer == 0 || count == 0u || count > 255u ||
        lba > 0x0FFFFFFFu) { /* LBA28 max */
        return false;
    }

    uint16_t base = ATA_PRIMARY_DATA;

    /* Sélectionner le drive (0 = master, 1 = slave) + bits hauts du LBA. */
    uint8_t drive_select = 0xE0u | ((drive & 1u) << 4u);
    drive_select |= (uint8_t)((lba >> 24) & 0x0Fu);
    cpu_out8((uint16_t)(base + ATA_PRIMARY_DRIVE - ATA_PRIMARY_DATA), drive_select);

    ata_wait_nobusy(base);

    /* Nombre de secteurs. */
    cpu_out8((uint16_t)(base + ATA_PRIMARY_SECCOUNT - ATA_PRIMARY_DATA), count);

    /* LBA28 : 28 bits sur 4 registres. */
    cpu_out8((uint16_t)(base + ATA_PRIMARY_LBA_LOW - ATA_PRIMARY_DATA),  (uint8_t)(lba & 0xFFu));
    cpu_out8((uint16_t)(base + ATA_PRIMARY_LBA_MID - ATA_PRIMARY_DATA),  (uint8_t)((lba >> 8) & 0xFFu));
    cpu_out8((uint16_t)(base + ATA_PRIMARY_LBA_HIGH - ATA_PRIMARY_DATA), (uint8_t)((lba >> 16) & 0xFFu));

    /* Commande READ SECTORS. */
    cpu_out8((uint16_t)(base + ATA_PRIMARY_COMMAND - ATA_PRIMARY_DATA), ATA_CMD_READ_SECTORS);

    uint16_t *buf16 = (uint16_t *)buffer;
    const uint64_t words_per_sector = ATA_SECTOR_SIZE / 2u;

    for (uint64_t sector = 0; sector < count; ++sector) {
        if (!ata_wait_drq(base)) {
            return false;
        }

        for (uint64_t w = 0; w < words_per_sector; ++w) {
            buf16[sector * words_per_sector + w] = cpu_in16((uint16_t)base);
        }
    }

    ata_wait_nobusy(base);
    return true;
}
