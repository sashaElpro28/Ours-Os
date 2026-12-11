/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_FS_FAT_H
#define OUR_OS_FS_FAT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FAT_MAX_FILENAME 12u
#define FAT_MAX_FILES 32u

struct fat_file {
    char name[FAT_MAX_FILENAME + 1];
    uint8_t extension[4];
    uint32_t size;
    uint32_t first_cluster;
    bool is_directory;
    bool used;
};

/* Initialise le système FAT depuis un buffer de secteur de démarrage. */
bool fat_init(const uint8_t *boot_sector);

/* Recherche un fichier par nom dans le répertoire racine. */
bool fat_find_file(const char *name, struct fat_file *file);

/* Charge un fichier entièrement en mémoire allouée par le PMM.
   Retourne l'adresse physique et met à jour *size. */
bool fat_load_file(const struct fat_file *file, uint64_t *physical_address, uint32_t *size);

/* Lit un cluster donné dans un buffer. */
bool fat_read_cluster(uint32_t cluster, uint8_t *buffer);

/* Accesseurs pour le shell et l'affichage. */
extern uint8_t fat_drive;
uint32_t fat_get_file_count(void);
struct fat_file *fat_get_files(void);
uint32_t fat_get_fat_type(void);

#endif
