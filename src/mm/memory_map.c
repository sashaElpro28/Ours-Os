/* SPDX-License-Identifier: GPL-2.0-only */

#include "memory_map.h"

#define PAGE_SIZE 4096u
#define MAX_MEMMAP_ENTRIES 8192u

static const struct limine_memmap_response *active_map;

static bool add_overflows_u64(uint64_t left, uint64_t right) {
    return left > UINT64_MAX - right;
}

static uint64_t first_full_page(uint64_t address) {
    return address / PAGE_SIZE + ((address % PAGE_SIZE) != 0u ? 1u : 0u);
}

bool memory_map_init(const struct limine_memmap_response *response,
                     struct memory_map_summary *summary) {
    if (response == 0 || summary == 0 || response->entries == 0 ||
        response->entry_count == 0u || response->entry_count > MAX_MEMMAP_ENTRIES) {
        return false;
    }

    struct memory_map_summary result = {0};
    result.entry_count = response->entry_count;

    for (uint64_t index = 0; index < response->entry_count; ++index) {
        const struct limine_memmap_entry *entry = response->entries[index];
        if (entry == 0 || entry->length == 0u ||
            add_overflows_u64(entry->base, entry->length)) {
            return false;
        }

        const uint64_t end = entry->base + entry->length;
        if (end > result.max_physical_address) {
            result.max_physical_address = end;
        }

        if (entry->type == LIMINE_MEMMAP_USABLE) {
            if (end > result.max_usable_physical_address) {
                result.max_usable_physical_address = end;
            }
            if (add_overflows_u64(result.usable_bytes, entry->length)) {
                return false;
            }
            result.usable_bytes += entry->length;

            const uint64_t first = first_full_page(entry->base);
            const uint64_t limit = end / PAGE_SIZE;
            if (limit > first) {
                const uint64_t pages = limit - first;
                if (add_overflows_u64(result.usable_full_pages, pages)) {
                    return false;
                }
                result.usable_full_pages += pages;
            }
        } else {
            ++result.reserved_entries;
        }
    }

    /* Limine supplies non-overlapping ranges; reject malformed maps rather than
       accidentally making reserved memory available to the page allocator. */
    for (uint64_t left_index = 0; left_index < response->entry_count; ++left_index) {
        const struct limine_memmap_entry *left = response->entries[left_index];
        const uint64_t left_end = left->base + left->length;
        for (uint64_t right_index = left_index + 1u;
             right_index < response->entry_count; ++right_index) {
            const struct limine_memmap_entry *right = response->entries[right_index];
            const uint64_t right_end = right->base + right->length;
            if (left->base < right_end && right->base < left_end) {
                return false;
            }
        }
    }

    if (result.max_physical_address == 0u ||
        result.max_usable_physical_address == 0u ||
        result.usable_full_pages == 0u) {
        return false;
    }

    active_map = response;
    *summary = result;
    return true;
}

const struct limine_memmap_response *memory_map_get_response(void) {
    return active_map;
}

bool memory_map_page_is_usable(uint64_t page_index) {
    if (active_map == 0 || page_index > UINT64_MAX / PAGE_SIZE) {
        return false;
    }

    const uint64_t page_base = page_index * PAGE_SIZE;
    const uint64_t page_end = page_base + PAGE_SIZE;
    if (page_end < page_base) {
        return false;
    }

    for (uint64_t index = 0; index < active_map->entry_count; ++index) {
        const struct limine_memmap_entry *entry = active_map->entries[index];
        if (entry->type == LIMINE_MEMMAP_USABLE &&
            page_base >= entry->base && page_end <= entry->base + entry->length) {
            return true;
        }
    }
    return false;
}

bool memory_map_range_is_usable(uint64_t base, uint64_t length) {
    if (active_map == 0 || length == 0u || add_overflows_u64(base, length)) {
        return false;
    }
    const uint64_t end = base + length;

    for (uint64_t index = 0; index < active_map->entry_count; ++index) {
        const struct limine_memmap_entry *entry = active_map->entries[index];
        if (entry->type == LIMINE_MEMMAP_USABLE && base >= entry->base &&
            end <= entry->base + entry->length) {
            return true;
        }
    }
    return false;
}

bool memory_map_range_overlaps_reserved(uint64_t base, uint64_t length) {
    if (active_map == 0 || length == 0u || add_overflows_u64(base, length)) {
        return true;
    }
    const uint64_t end = base + length;

    for (uint64_t index = 0; index < active_map->entry_count; ++index) {
        const struct limine_memmap_entry *entry = active_map->entries[index];
        if (entry->type == LIMINE_MEMMAP_USABLE) {
            continue;
        }
        const uint64_t entry_end = entry->base + entry->length;
        if (base < entry_end && entry->base < end) {
            return true;
        }
    }
    return false;
}
