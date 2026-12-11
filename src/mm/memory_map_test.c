/* SPDX-License-Identifier: GPL-2.0-only */

#include "memory_map_test.h"

#include "memory_map.h"

static bool rejected_without_changing_summary(
    const struct limine_memmap_response *response,
    struct memory_map_summary *summary) {
    const struct memory_map_summary before = *summary;
    if (memory_map_init(response, summary)) {
        return false;
    }
    return summary->entry_count == before.entry_count &&
        summary->max_physical_address == before.max_physical_address &&
        summary->max_usable_physical_address == before.max_usable_physical_address &&
        summary->usable_bytes == before.usable_bytes &&
        summary->usable_full_pages == before.usable_full_pages &&
        summary->reserved_entries == before.reserved_entries;
}

bool memory_map_validation_self_test(void) {
    struct memory_map_summary summary = {
        .entry_count = 11u,
        .max_physical_address = 12u,
        .max_usable_physical_address = 13u,
        .usable_bytes = 14u,
        .usable_full_pages = 15u,
        .reserved_entries = 16u
    };

    struct limine_memmap_entry entries[2];
    struct limine_memmap_entry *entry_pointers[2] = { &entries[0], &entries[1] };
    struct limine_memmap_response response = {
        .revision = 0,
        .entry_count = 1,
        .entries = entry_pointers
    };

    if (!rejected_without_changing_summary(0, &summary)) {
        return false;
    }
    response.entry_count = 0;
    if (!rejected_without_changing_summary(&response, &summary)) {
        return false;
    }
    response.entry_count = 1;

    response.entries = 0;
    if (!rejected_without_changing_summary(&response, &summary)) {
        return false;
    }
    response.entries = entry_pointers;
    entry_pointers[0] = 0;
    if (!rejected_without_changing_summary(&response, &summary)) {
        return false;
    }
    entry_pointers[0] = &entries[0];

    response.entry_count = 8193u;
    if (!rejected_without_changing_summary(&response, &summary)) {
        return false;
    }
    response.entry_count = 1u;

    entries[0] = (struct limine_memmap_entry) {
        .base = 0x1000u,
        .length = 0u,
        .type = LIMINE_MEMMAP_USABLE
    };
    if (!rejected_without_changing_summary(&response, &summary)) {
        return false;
    }

    entries[0] = (struct limine_memmap_entry) {
        .base = UINT64_MAX - 0x7ffu,
        .length = 0x1000u,
        .type = LIMINE_MEMMAP_USABLE
    };
    if (!rejected_without_changing_summary(&response, &summary)) {
        return false; /* base + length overflow */
    }

    entries[0] = (struct limine_memmap_entry) {
        .base = 0x1001u,
        .length = 0x7feu,
        .type = LIMINE_MEMMAP_USABLE
    };
    if (!rejected_without_changing_summary(&response, &summary)) {
        return false; /* no complete 4 KiB page */
    }

    entries[0] = (struct limine_memmap_entry) {
        .base = 0x1000u,
        .length = 0x3000u,
        .type = LIMINE_MEMMAP_USABLE
    };
    entries[1] = (struct limine_memmap_entry) {
        .base = 0x3000u,
        .length = 0x1000u,
        .type = LIMINE_MEMMAP_RESERVED
    };
    response.entry_count = 2;
    return rejected_without_changing_summary(&response, &summary); /* overlap */
}
