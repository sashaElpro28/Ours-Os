/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_MM_MEMORY_MAP_H
#define OUR_OS_MM_MEMORY_MAP_H

#include <stdbool.h>
#include <stdint.h>

#include "limine.h"

struct memory_map_summary {
    uint64_t entry_count;
    uint64_t max_physical_address;
    uint64_t max_usable_physical_address;
    uint64_t usable_bytes;
    uint64_t usable_full_pages;
    uint64_t reserved_entries;
};

bool memory_map_init(const struct limine_memmap_response *response,
                     struct memory_map_summary *summary);
const struct limine_memmap_response *memory_map_get_response(void);
bool memory_map_page_is_usable(uint64_t page_index);
bool memory_map_range_is_usable(uint64_t base, uint64_t length);
bool memory_map_range_overlaps_reserved(uint64_t base, uint64_t length);

#endif
