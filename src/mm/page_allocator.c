/* SPDX-License-Identifier: GPL-2.0-only */

#include "page_allocator.h"

#include "memory_map.h"

#include <stddef.h>

struct allocator_state {
    uint8_t *bitmap;
    uint64_t bitmap_physical_address;
    uint64_t bitmap_size_bytes;
    uint64_t bitmap_pages;
    uint64_t bitmap_reserved_bytes;
    uint64_t kernel_physical_base;
    uint64_t kernel_physical_size;
    uint64_t page_count;
    uint64_t usable_pages;
    uint64_t free_pages;
    uint64_t next_hint;
    uint64_t hhdm_offset;
    bool initialized;
};

static struct allocator_state state;

static bool add_overflows_u64(uint64_t left, uint64_t right) {
    return left > UINT64_MAX - right;
}

static uint64_t div_round_up(uint64_t value, uint64_t divisor) {
    return value / divisor + ((value % divisor) != 0u ? 1u : 0u);
}

static uint64_t first_page_at_or_after(uint64_t address) {
    return div_round_up(address, PHYS_PAGE_SIZE);
}

static bool bit_is_set(uint64_t page) {
    return (state.bitmap[page >> 3] & (uint8_t)(1u << (page & 7u))) != 0u;
}

static void set_page_used(uint64_t page) {
    state.bitmap[page >> 3] |= (uint8_t)(1u << (page & 7u));
}

static void set_page_free(uint64_t page) {
    state.bitmap[page >> 3] &= (uint8_t)~(uint8_t)(1u << (page & 7u));
}

static void clear_page_range(uint64_t first, uint64_t limit) {
    while (first < limit && (first & 7u) != 0u) {
        set_page_free(first++);
    }

    uint64_t byte_index = first >> 3;
    uint64_t full_bytes = (limit - first) >> 3;
    for (uint64_t index = 0; index < full_bytes; ++index) {
        state.bitmap[byte_index + index] = 0u;
    }
    first += full_bytes * 8u;

    while (first < limit) {
        set_page_free(first++);
    }
}

static bool ranges_overlap(uint64_t left_base, uint64_t left_size,
                           uint64_t right_base, uint64_t right_size) {
    if (left_size == 0u || right_size == 0u ||
        add_overflows_u64(left_base, left_size) ||
        add_overflows_u64(right_base, right_size)) {
        return true;
    }
    return left_base < right_base + right_size &&
        right_base < left_base + left_size;
}

static bool find_bitmap_region(uint64_t bitmap_pages,
                               uint64_t bitmap_size,
                               uint64_t kernel_physical_base,
                               uint64_t kernel_physical_size,
                               uint64_t *physical_address) {
    const struct limine_memmap_response *map = memory_map_get_response();
    if (map == 0 || physical_address == 0) {
        return false;
    }

    bool found = false;
    uint64_t lowest_candidate = UINT64_MAX;
    for (uint64_t index = 0; index < map->entry_count; ++index) {
        const struct limine_memmap_entry *entry = map->entries[index];
        if (entry->type != LIMINE_MEMMAP_USABLE) {
            continue;
        }

        uint64_t first_page = first_page_at_or_after(entry->base);
        if (first_page == 0u) {
            first_page = 1u; /* Keep the null physical page permanently reserved. */
        }
        const uint64_t page_limit = (entry->base + entry->length) / PHYS_PAGE_SIZE;
        while (page_limit >= first_page && page_limit - first_page >= bitmap_pages) {
            const uint64_t candidate = first_page * PHYS_PAGE_SIZE;
            if (!ranges_overlap(candidate, bitmap_size,
                                kernel_physical_base, kernel_physical_size) &&
                memory_map_range_is_usable(candidate, bitmap_size) &&
                !memory_map_range_overlaps_reserved(candidate, bitmap_size)) {
                if (candidate < lowest_candidate) {
                    lowest_candidate = candidate;
                    found = true;
                }
                break;
            }

            const uint64_t candidate_end = candidate + bitmap_size;
            if (candidate < kernel_physical_base &&
                candidate_end > kernel_physical_base) {
                first_page = div_round_up(kernel_physical_base, PHYS_PAGE_SIZE);
            } else if (candidate >= kernel_physical_base &&
                       candidate < kernel_physical_base + kernel_physical_size) {
                first_page = div_round_up(kernel_physical_base + kernel_physical_size,
                                          PHYS_PAGE_SIZE);
            } else {
                break;
            }
        }
    }

    if (!found) {
        return false;
    }
    *physical_address = lowest_candidate;
    return true;
}

bool page_allocator_init(uint64_t hhdm_offset,
                         uint64_t kernel_physical_base,
                         uint64_t kernel_physical_size) {
    if (state.initialized || hhdm_offset == 0u || kernel_physical_size == 0u ||
        add_overflows_u64(kernel_physical_base, kernel_physical_size)) {
        return false;
    }

    struct memory_map_summary summary;
    const struct limine_memmap_response *map = memory_map_get_response();
    if (map == 0 || !memory_map_init(map, &summary)) {
        return false;
    }

    /* Reserved MMIO holes can extend far beyond RAM. Only usable PFNs need bits. */
    const uint64_t page_count = div_round_up(summary.max_usable_physical_address,
                                             PHYS_PAGE_SIZE);
    if (page_count == 0u || add_overflows_u64(page_count, 7u)) {
        return false;
    }
    const uint64_t bitmap_size = (page_count + 7u) / 8u;
    const uint64_t bitmap_pages = div_round_up(bitmap_size, PHYS_PAGE_SIZE);
    if (bitmap_pages == 0u || bitmap_pages > UINT64_MAX / PHYS_PAGE_SIZE) {
        return false;
    }
    const uint64_t bitmap_allocation_size = bitmap_pages * PHYS_PAGE_SIZE;

    uint64_t bitmap_physical_address;
    if (!find_bitmap_region(bitmap_pages, bitmap_allocation_size,
                            kernel_physical_base, kernel_physical_size,
                            &bitmap_physical_address) ||
        add_overflows_u64(hhdm_offset, bitmap_physical_address) ||
        hhdm_offset + bitmap_physical_address > UINTPTR_MAX) {
        return false;
    }

    state.bitmap = (uint8_t *)(uintptr_t)(hhdm_offset + bitmap_physical_address);
    state.bitmap_physical_address = bitmap_physical_address;
    state.bitmap_size_bytes = bitmap_size;
    state.bitmap_pages = bitmap_pages;
    state.bitmap_reserved_bytes = bitmap_allocation_size;
    state.kernel_physical_base = kernel_physical_base;
    state.kernel_physical_size = kernel_physical_size;
    state.page_count = page_count;
    state.usable_pages = summary.usable_full_pages;
    state.free_pages = 0u;
    state.next_hint = 1u;
    state.hhdm_offset = hhdm_offset;

    for (uint64_t byte = 0; byte < bitmap_allocation_size; ++byte) {
        state.bitmap[byte] = 0xffu;
    }

    for (uint64_t index = 0; index < map->entry_count; ++index) {
        const struct limine_memmap_entry *entry = map->entries[index];
        if (entry->type != LIMINE_MEMMAP_USABLE) {
            continue;
        }

        const uint64_t first = first_page_at_or_after(entry->base);
        const uint64_t limit = (entry->base + entry->length) / PHYS_PAGE_SIZE;
        if (limit > first) {
            clear_page_range(first, limit);
            state.free_pages += limit - first;
        }
    }

    const uint64_t first_metadata_page = bitmap_physical_address / PHYS_PAGE_SIZE;
    if (first_metadata_page > page_count ||
        bitmap_pages > page_count - first_metadata_page ||
        !memory_map_range_is_usable(bitmap_physical_address, bitmap_allocation_size) ||
        memory_map_range_overlaps_reserved(bitmap_physical_address, bitmap_allocation_size) ||
        ranges_overlap(bitmap_physical_address, bitmap_allocation_size,
                       kernel_physical_base, kernel_physical_size)) {
        return false;
    }

    for (uint64_t page = first_metadata_page;
         page < first_metadata_page + bitmap_pages; ++page) {
        if (!bit_is_set(page)) {
            set_page_used(page);
            --state.free_pages;
        }
    }

    if (!bit_is_set(0u)) {
        set_page_used(0u);
        --state.free_pages;
    }

    state.initialized = true;
    return true;
}

bool page_allocator_get_info(struct page_allocator_info *info) {
    if (!state.initialized || info == 0) {
        return false;
    }

    *info = (struct page_allocator_info) {
        .managed_pages = state.page_count,
        .usable_pages = state.usable_pages,
        .free_pages = state.free_pages,
        .bitmap_physical_address = state.bitmap_physical_address,
        .bitmap_size_bytes = state.bitmap_size_bytes,
        .bitmap_reserved_pages = state.bitmap_pages,
        .bitmap_reserved_bytes = state.bitmap_reserved_bytes,
        .kernel_physical_base = state.kernel_physical_base,
        .kernel_physical_size = state.kernel_physical_size,
        .hhdm_offset = state.hhdm_offset
    };
    return true;
}

static bool find_free_run(uint64_t first_page, uint64_t page_limit,
                          uint64_t count, uint64_t *result) {
    if (first_page == 0u) {
        first_page = 1u;
    }
    if (first_page >= page_limit || count > page_limit - first_page) {
        return false;
    }

    uint64_t candidate = first_page;
    while (count <= page_limit - candidate) {
        uint64_t run = 0u;
        while (run < count) {
            const uint64_t page = candidate + run;
            if (bit_is_set(page) || !memory_map_page_is_usable(page)) {
                break;
            }
            ++run;
        }
        if (run == count) {
            *result = candidate;
            return true;
        }
        candidate += run + 1u;
    }
    return false;
}

bool phys_pages_alloc(uint64_t count, uint64_t *physical_address) {
    if (!state.initialized || physical_address == 0 || count == 0u ||
        count > state.free_pages || count >= state.page_count) {
        return false;
    }

    uint64_t first_page;
    bool found = find_free_run(state.next_hint, state.page_count, count, &first_page);
    if (!found && state.next_hint > 1u) {
        /* Scan the full physical range on fallback so a run crossing the hint
           boundary is not reported as exhausted. */
        found = find_free_run(1u, state.page_count, count, &first_page);
    }
    if (!found) {
        return false;
    }

    for (uint64_t offset = 0; offset < count; ++offset) {
        set_page_used(first_page + offset);
    }
    state.free_pages -= count;
    state.next_hint = first_page + count;
    if (state.next_hint >= state.page_count) {
        state.next_hint = 1u;
    }
    *physical_address = first_page * PHYS_PAGE_SIZE;
    return true;
}

bool phys_page_alloc(uint64_t *physical_address) {
    return phys_pages_alloc(1u, physical_address);
}

bool phys_pages_free(uint64_t physical_address, uint64_t count) {
    if (!state.initialized || count == 0u ||
        (physical_address & (PHYS_PAGE_SIZE - 1u)) != 0u) {
        return false;
    }

    const uint64_t first_page = physical_address / PHYS_PAGE_SIZE;
    if (first_page == 0u || first_page >= state.page_count ||
        count > state.page_count - first_page ||
        state.free_pages > state.page_count - count) {
        return false;
    }

    const uint64_t metadata_first = state.bitmap_physical_address / PHYS_PAGE_SIZE;
    for (uint64_t offset = 0; offset < count; ++offset) {
        const uint64_t page = first_page + offset;
        if (!bit_is_set(page) || !memory_map_page_is_usable(page) ||
            (page >= metadata_first && page - metadata_first < state.bitmap_pages)) {
            return false;
        }
    }

    for (uint64_t offset = 0; offset < count; ++offset) {
        set_page_free(first_page + offset);
    }
    state.free_pages += count;
    if (first_page < state.next_hint) {
        state.next_hint = first_page;
    }
    return true;
}

bool phys_page_free(uint64_t physical_address) {
    return phys_pages_free(physical_address, 1u);
}

bool phys_page_is_used(uint64_t physical_address) {
    if (!state.initialized ||
        (physical_address & (PHYS_PAGE_SIZE - 1u)) != 0u) {
        return false;
    }
    const uint64_t page = physical_address / PHYS_PAGE_SIZE;
    return page < state.page_count && bit_is_set(page);
}

void *pmm_phys_to_hhdm(uint64_t physical_address) {
    if (!state.initialized ||
        !memory_map_page_is_usable(physical_address / PHYS_PAGE_SIZE) ||
        add_overflows_u64(state.hhdm_offset, physical_address) ||
        state.hhdm_offset + physical_address > UINTPTR_MAX) {
        return 0;
    }
    return (void *)(uintptr_t)(state.hhdm_offset + physical_address);
}
