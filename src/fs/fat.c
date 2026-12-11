/* SPDX-License-Identifier: GPL-2.0-only */

#include "fat.h"
#include "../arch/x86_64/ata.h"
#include "../mm/page_allocator.h"

#include <stdint.h>

static uint16_t fat_bytes_per_sector = 512u;
static uint8_t  fat_sectors_per_cluster = 1u;
static uint16_t fat_reserved_sectors = 0u;
static uint8_t  fat_num_fats = 0u;
static uint16_t fat_root_entries = 0u;
static uint16_t fat_sectors_per_fat = 0u;
static uint32_t fat_total_sectors = 0u;
static uint32_t fat_first_data_sector = 0u;
static uint32_t fat_first_root_dir_sector = 0u;
static uint32_t fat_data_sectors = 0u;
static uint32_t fat_total_clusters = 0u;
static uint8_t  fat_fat_type = 0u; /* 12, 16 ou 32 */

uint8_t  fat_drive = 0u;
static uint32_t fat_lba_base = 0u; /* LBA du début de la partition (0 = disque complet) */

static struct fat_file fat_files[FAT_MAX_FILES];
static uint32_t fat_file_count = 0u;

static bool fat_strcmp(const char *a, const char *b) {
    while (*a != '\0' && *b != '\0') {
        if (*a != *b) return false;
        ++a;
        ++b;
    }
    return *a == *b;
}

static uint16_t read_u16_le(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t read_u32_le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t fat_cluster_to_lba(uint32_t cluster) {
    return fat_first_data_sector + ((cluster - 2u) * (uint32_t)fat_sectors_per_cluster);
}

static uint32_t fat_next_cluster(uint32_t cluster) {
    if (fat_fat_type == 12u) {
        uint32_t fat_offset = cluster + (cluster / 2u);
        uint32_t sector = fat_reserved_sectors + (fat_offset / fat_bytes_per_sector);
        uint32_t offset = fat_offset % fat_bytes_per_sector;

        uint8_t sector_buf[ATA_SECTOR_SIZE];
        if (!ata_read_sectors(fat_drive, fat_lba_base + sector, 1u, sector_buf)) {
            return 0xFFFFFFFFu;
        }

        uint16_t value;
        if (cluster & 1u) {
            value = (uint16_t)(sector_buf[offset] | ((uint16_t)(sector_buf[offset + 1] & 0x0Fu) << 8));
        } else {
            value = (uint16_t)(sector_buf[offset] | ((uint16_t)sector_buf[offset + 1] << 4));
        }
        return (uint32_t)value & 0xFFFu;
    } else if (fat_fat_type == 16u) {
        uint32_t fat_offset = cluster * 2u;
        uint32_t sector = fat_reserved_sectors + (fat_offset / fat_bytes_per_sector);
        uint32_t offset = fat_offset % fat_bytes_per_sector;

        uint8_t sector_buf[ATA_SECTOR_SIZE];
        if (!ata_read_sectors(fat_drive, fat_lba_base + sector, 1u, sector_buf)) {
            return 0xFFFFFFFFu;
        }

        return (uint32_t)read_u16_le(&sector_buf[offset]) & 0xFFFFu;
    } else if (fat_fat_type == 32u) {
        uint32_t fat_offset = cluster * 4u;
        uint32_t sector = fat_reserved_sectors + (fat_offset / fat_bytes_per_sector);
        uint32_t offset = fat_offset % fat_bytes_per_sector;

        uint8_t sector_buf[ATA_SECTOR_SIZE];
        if (!ata_read_sectors(fat_drive, fat_lba_base + sector, 1u, sector_buf)) {
            return 0xFFFFFFFFu;
        }

        return read_u32_le(&sector_buf[offset]) & 0x0FFFFFFFu;
    }
    return 0xFFFFFFFFu;
}

bool fat_init(const uint8_t *boot_sector) {
    if (boot_sector == 0) {
        return false;
    }

    /* Vérifier la signature 0xAA55. */
    if (read_u16_le(&boot_sector[510]) != 0xAA55u) {
        return false;
    }

    fat_bytes_per_sector = read_u16_le(&boot_sector[0x0B]);
    fat_sectors_per_cluster = boot_sector[0x0D];
    fat_reserved_sectors = read_u16_le(&boot_sector[0x0E]);
    fat_num_fats = boot_sector[0x10];
    fat_root_entries = read_u16_le(&boot_sector[0x11]);
    fat_sectors_per_fat = read_u16_le(&boot_sector[0x16]);
    fat_total_sectors = read_u16_le(&boot_sector[0x13]);
    if (fat_total_sectors == 0u) {
        fat_total_sectors = read_u32_le(&boot_sector[0x20]);
    }

    if (fat_bytes_per_sector != ATA_SECTOR_SIZE) {
        return false;
    }

    /* Déterminer le type FAT. */
    uint32_t root_dir_sectors = ((fat_root_entries * 32u) + (fat_bytes_per_sector - 1u)) / fat_bytes_per_sector;

    uint32_t temp = fat_total_sectors -
        (fat_reserved_sectors + (fat_num_fats * fat_sectors_per_fat) + root_dir_sectors);
    fat_data_sectors = temp;
    fat_total_clusters = fat_data_sectors / fat_sectors_per_cluster;

    if (fat_total_clusters < 4085u) {
        fat_fat_type = 12u;
    } else if (fat_total_clusters < 65525u) {
        fat_fat_type = 16u;
    } else {
        fat_fat_type = 32u;
        fat_sectors_per_fat = read_u32_le(&boot_sector[0x24]);
    }

    fat_first_root_dir_sector = fat_reserved_sectors + (fat_num_fats * fat_sectors_per_fat);
    fat_first_data_sector = fat_first_root_dir_sector + root_dir_sectors;

    /* Parser le répertoire racine. */
    fat_file_count = 0u;
    for (uint32_t sector = fat_first_root_dir_sector;
         sector < fat_first_root_dir_sector + root_dir_sectors && fat_file_count < FAT_MAX_FILES;
         ++sector) {
        uint8_t dir_buf[ATA_SECTOR_SIZE];
        if (!ata_read_sectors(fat_drive, fat_lba_base + sector, 1u, dir_buf)) {
            continue;
        }

        for (uint32_t i = 0; i < fat_bytes_per_sector / 32u && fat_file_count < FAT_MAX_FILES; ++i) {
            const uint8_t *entry = &dir_buf[i * 32u];
            if (entry[0] == 0x00u) {
                break; /* Fin du répertoire. */
            }
            if (entry[0] == 0xE5u || (entry[11] & 0x0Fu) == 0x0Fu) {
                continue; /* Entrée effacée ou nom long. */
            }

            struct fat_file *file = &fat_files[fat_file_count++];
            for (uint32_t j = 0; j < 8u; ++j) {
                file->name[j] = (char)entry[j];
            }
            file->name[8] = '\0';
            /* Supprimer les espaces. */
            uint32_t len = 8u;
            while (len > 0u && file->name[len - 1] == ' ') {
                file->name[--len] = '\0';
            }

            for (uint32_t j = 0; j < 3u; ++j) {
                file->extension[j] = entry[8 + j];
            }
            file->extension[3] = '\0';
            while (len > 0u && file->extension[len - 1] == ' ') {
                file->extension[--len] = '\0';
            }

            uint16_t attr = entry[11];
            file->is_directory = (attr & 0x10u) != 0u;
            file->size = read_u32_le(&entry[28]);
            uint16_t first_cluster_lo = read_u16_le(&entry[26]);
            uint16_t first_cluster_hi = read_u16_le(&entry[20]);
            file->first_cluster = ((uint32_t)first_cluster_hi << 16) | first_cluster_lo;
            file->used = true;
        }
    }

    return true;
}

bool fat_find_file(const char *name, struct fat_file *file) {
    if (name == 0 || file == 0) {
        return false;
    }

    for (uint32_t i = 0; i < fat_file_count; ++i) {
        if (!fat_files[i].used) {
            continue;
        }
        if (fat_files[i].is_directory) {
            continue;
        }

        /* Construire le nom complet "NOM.EXT". */
        char full[FAT_MAX_FILENAME + 5];
        uint32_t pos = 0;
        for (uint32_t j = 0; j < FAT_MAX_FILENAME && fat_files[i].name[j] != '\0'; ++j) {
            full[pos++] = fat_files[i].name[j];
        }
        bool has_ext = false;
        for (uint32_t j = 0; j < 3u && fat_files[i].extension[j] != '\0'; ++j) {
            if (!has_ext) {
                full[pos++] = '.';
                has_ext = true;
            }
            full[pos++] = fat_files[i].extension[j];
        }
        full[pos] = '\0';

        if (fat_strcmp(full, name)) {
            *file = fat_files[i];
            return true;
        }
    }
    return false;
}

bool fat_load_file(const struct fat_file *file, uint64_t *physical_address, uint32_t *size) {
    if (file == 0 || physical_address == 0 || size == 0 || file->first_cluster < 2u) {
        return false;
    }

    uint32_t file_size = file->size;
    uint32_t cluster = file->first_cluster;
    uint32_t bytes_per_cluster = fat_bytes_per_sector * fat_sectors_per_cluster;

    /* Allouer assez de pages pour tout le fichier. */
    uint32_t total_bytes = file_size;
    uint32_t total_pages = (total_bytes + 4095u) / 4096u;

    uint64_t alloc_base = 0u;
    if (!phys_pages_alloc(total_pages, &alloc_base)) {
        return false;
    }

    uint8_t *dest = (uint8_t *)(uintptr_t)alloc_base;
    uint32_t bytes_left = file_size;

    while (bytes_left > 0u && cluster != 0u && cluster != 0xFFFFFFFFu) {
        uint8_t cluster_buf[ATA_SECTOR_SIZE * 16]; /* Max 16 secteurs par cluster */
        if (!ata_read_sectors(fat_drive, fat_lba_base + fat_cluster_to_lba(cluster),
                              fat_sectors_per_cluster, cluster_buf)) {
            phys_pages_free(alloc_base, total_pages);
            return false;
        }

        uint32_t copy_bytes = bytes_left < bytes_per_cluster ? bytes_left : bytes_per_cluster;
        for (uint32_t i = 0; i < copy_bytes; ++i) {
            dest[file_size - bytes_left + i] = cluster_buf[i];
        }
        bytes_left -= copy_bytes;

        cluster = fat_next_cluster(cluster);
        if (cluster >= 0xFFF8u) { /* Fin de chaîne. */
            break;
        }
    }

    *physical_address = alloc_base;
    *size = file_size;
    return true;
}

bool fat_read_cluster(uint32_t cluster, uint8_t *buffer) {
    if (buffer == 0 || cluster < 2u) {
        return false;
    }
    return ata_read_sectors(fat_drive, fat_lba_base + fat_cluster_to_lba(cluster),
                            fat_sectors_per_cluster, buffer);
}

uint32_t fat_get_file_count(void) {
    return fat_file_count;
}

struct fat_file *fat_get_files(void) {
    return fat_files;
}

uint32_t fat_get_fat_type(void) {
    return fat_fat_type;
}
