/* SPDX-License-Identifier: GPL-2.0-only */

#include "page_allocator_test.h"

#include "memory_map.h"
#include "page_allocator.h"

#define EXHAUSTION_TEST_CAPACITY 65536u
#define MULTI_ALLOC_TEST_COUNT 8u

/* QEMU's 256 MiB test machine has fewer than 65,536 allocatable pages. */
static uint64_t exhaustion_test_pages[EXHAUSTION_TEST_CAPACITY];

static bool ranges_overlap(uint64_t left_base, uint64_t left_size,
                           uint64_t right_base, uint64_t right_size) {
    if (left_size == 0u || right_size == 0u ||
        left_base > UINT64_MAX - left_size ||
        right_base > UINT64_MAX - right_size) {
        return true;
    }
    return left_base < right_base + right_size &&
        right_base < left_base + left_size;
}

static bool test_bitmap_reservation(const struct page_allocator_info *info) {
    if (!memory_map_range_is_usable(info->bitmap_physical_address,
                                    info->bitmap_reserved_bytes) ||
        memory_map_range_overlaps_reserved(info->bitmap_physical_address,
                                           info->bitmap_reserved_bytes) ||
        ranges_overlap(info->bitmap_physical_address, info->bitmap_reserved_bytes,
                       info->kernel_physical_base, info->kernel_physical_size)) {
        return false;
    }

    for (uint64_t index = 0; index < info->bitmap_reserved_pages; ++index) {
        const uint64_t page = info->bitmap_physical_address +
            index * PHYS_PAGE_SIZE;
        if (!phys_page_is_used(page)) {
            return false;
        }
    }
    return true;
}

static bool test_multiple_allocations(struct page_allocator_info initial) {
    uint64_t pages[MULTI_ALLOC_TEST_COUNT];
    for (uint64_t index = 0; index < MULTI_ALLOC_TEST_COUNT; ++index) {
        if (!phys_page_alloc(&pages[index]) ||
            pages[index] == 0u ||
            (pages[index] & (PHYS_PAGE_SIZE - 1u)) != 0u ||
            !memory_map_page_is_usable(pages[index] / PHYS_PAGE_SIZE)) {
            return false;
        }
        for (uint64_t previous = 0; previous < index; ++previous) {
            if (pages[index] == pages[previous]) {
                return false;
            }
        }
        void *direct_map = pmm_phys_to_hhdm(pages[index]);
        if (direct_map == 0 ||
            (uint64_t)(uintptr_t)direct_map != initial.hhdm_offset + pages[index]) {
            return false;
        }
    }

    struct page_allocator_info during;
    if (!page_allocator_get_info(&during) ||
        during.free_pages != initial.free_pages - MULTI_ALLOC_TEST_COUNT) {
        return false;
    }

    for (uint64_t index = 0; index < MULTI_ALLOC_TEST_COUNT; ++index) {
        if (!phys_page_free(pages[index])) {
            return false;
        }
    }
    if (phys_page_free(pages[0])) {
        return false; /* double free */
    }

    struct page_allocator_info after;
    return page_allocator_get_info(&after) && after.free_pages == initial.free_pages;
}

static bool test_contiguous_allocation(struct page_allocator_info initial) {
    const uint64_t count = 4u;
    uint64_t base = UINT64_MAX;
    if (!phys_pages_alloc(count, &base) || base == 0u ||
        (base & (PHYS_PAGE_SIZE - 1u)) != 0u) {
        return false;
    }

    for (uint64_t offset = 0; offset < count; ++offset) {
        if (!memory_map_page_is_usable(base / PHYS_PAGE_SIZE + offset) ||
            !phys_page_is_used(base + offset * PHYS_PAGE_SIZE)) {
            return false;
        }
    }
    struct page_allocator_info during;
    if (!page_allocator_get_info(&during) ||
        during.free_pages != initial.free_pages - count) {
        return false;
    }

    if (phys_pages_free(base + 1u, count) || phys_pages_free(base, 0u) ||
        !phys_pages_free(base, count) || phys_pages_free(base, count)) {
        return false;
    }
    struct page_allocator_info after;
    if (!page_allocator_get_info(&after) || after.free_pages != initial.free_pages) {
        return false;
    }

    if (initial.free_pages == UINT64_MAX) {
        return false;
    }
    uint64_t sentinel = 0xfeedfacecafebeefull;
    return !phys_pages_alloc(initial.free_pages + 1u, &sentinel) &&
        sentinel == 0xfeedfacecafebeefull;
}

static bool test_invalid_ranges(struct page_allocator_info before) {
    uint64_t sentinel = 0xfeedfacecafebeefull;
    if (phys_pages_alloc(0u, &sentinel) ||
        phys_pages_alloc(UINT64_MAX, &sentinel) ||
        phys_pages_free(0u, 1u) ||
        phys_pages_free(UINT64_MAX & ~(uint64_t)(PHYS_PAGE_SIZE - 1u), 2u) ||
        phys_page_is_used(0x123u) ||
        pmm_phys_to_hhdm(UINT64_MAX) != 0 ||
        sentinel != 0xfeedfacecafebeefull) {
        return false;
    }

    struct page_allocator_info after;
    return page_allocator_get_info(&after) && after.free_pages == before.free_pages;
}

static bool test_range_free_is_atomic(struct page_allocator_info before) {
    uint64_t base;
    if (!phys_pages_alloc(4u, &base) ||
        !phys_page_free(base + 2u * PHYS_PAGE_SIZE)) {
        return false;
    }

    struct page_allocator_info during;
    if (!page_allocator_get_info(&during) ||
        during.free_pages != before.free_pages - 3u ||
        phys_pages_free(base, 4u) ||
        !phys_page_is_used(base) ||
        !phys_page_is_used(base + PHYS_PAGE_SIZE) ||
        phys_page_is_used(base + 2u * PHYS_PAGE_SIZE) ||
        !phys_page_is_used(base + 3u * PHYS_PAGE_SIZE)) {
        return false;
    }

    if (!phys_page_free(base) || !phys_page_free(base + PHYS_PAGE_SIZE) ||
        !phys_page_free(base + 3u * PHYS_PAGE_SIZE)) {
        return false;
    }
    struct page_allocator_info after;
    return page_allocator_get_info(&after) && after.free_pages == before.free_pages;
}

static bool test_reserved_memory_rejected(const struct page_allocator_info *info) {
    if (phys_page_free(0u) ||
        phys_page_free(info->bitmap_physical_address) ||
        phys_page_free(0x123u)) {
        return false;
    }

    const struct limine_memmap_response *map = memory_map_get_response();
    if (map == 0) {
        return false;
    }
    for (uint64_t index = 0; index < map->entry_count; ++index) {
        const struct limine_memmap_entry *entry = map->entries[index];
        if (entry->type == LIMINE_MEMMAP_USABLE) {
            continue;
        }
        const uint64_t first_page = entry->base / PHYS_PAGE_SIZE +
            ((entry->base % PHYS_PAGE_SIZE) != 0u ? 1u : 0u);
        const uint64_t page_base = first_page * PHYS_PAGE_SIZE;
        const uint64_t entry_end = entry->base + entry->length;
        if (page_base <= UINT64_MAX - PHYS_PAGE_SIZE &&
            page_base + PHYS_PAGE_SIZE <= entry_end) {
            return !phys_page_free(page_base);
        }
    }
    return false;
}

static bool test_out_of_memory(void) {
    struct page_allocator_info before;
    if (!page_allocator_get_info(&before) || before.free_pages == UINT64_MAX) {
        return false;
    }

    /* On larger machines keep boot tests bounded; the 256 MiB QEMU target
       still exercises genuine exhaustion using the complete address list. */
    if (before.free_pages > EXHAUSTION_TEST_CAPACITY) {
        uint64_t sentinel = 0xfeedfacecafebeefull;
        struct page_allocator_info after;
        return !phys_pages_alloc(before.free_pages + 1u, &sentinel) &&
            sentinel == 0xfeedfacecafebeefull &&
            page_allocator_get_info(&after) && after.free_pages == before.free_pages;
    }

    uint64_t allocated = 0u;
    while (allocated < EXHAUSTION_TEST_CAPACITY &&
           phys_page_alloc(&exhaustion_test_pages[allocated])) {
        const uint64_t address = exhaustion_test_pages[allocated];
        if (address == 0u || (address & (PHYS_PAGE_SIZE - 1u)) != 0u ||
            !memory_map_page_is_usable(address / PHYS_PAGE_SIZE)) {
            return false;
        }
        ++allocated;
    }

    struct page_allocator_info exhausted;
    uint64_t sentinel = 0xfeedfacecafebeefull;
    const bool exhausted_cleanly = page_allocator_get_info(&exhausted) &&
        exhausted.free_pages == 0u &&
        !phys_page_alloc(&sentinel) &&
        sentinel == 0xfeedfacecafebeefull;

    bool all_pages_returned = true;
    while (allocated != 0u) {
        --allocated;
        if (!phys_page_free(exhaustion_test_pages[allocated])) {
            all_pages_returned = false;
        }
    }

    struct page_allocator_info after;
    return exhausted_cleanly && all_pages_returned &&
        page_allocator_get_info(&after) && after.free_pages == before.free_pages;
}

bool page_allocator_self_test(void) {
    struct page_allocator_info info;
    if (!page_allocator_get_info(&info) || info.free_pages < MULTI_ALLOC_TEST_COUNT) {
        return false;
    }

    return test_reserved_memory_rejected(&info) &&
        test_bitmap_reservation(&info) &&
        test_invalid_ranges(info) &&
        test_multiple_allocations(info) &&
        test_contiguous_allocation(info) &&
        test_range_free_is_atomic(info) &&
        test_out_of_memory();
}
