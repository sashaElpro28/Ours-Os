/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_MM_PAGE_ALLOCATOR_H
#define OUR_OS_MM_PAGE_ALLOCATOR_H

#include <stdbool.h>
#include <stdint.h>

#define PHYS_PAGE_SIZE 4096u

struct page_allocator_info {
    uint64_t managed_pages;
    uint64_t usable_pages;
    uint64_t free_pages;
    uint64_t bitmap_physical_address;
    uint64_t bitmap_size_bytes;
    uint64_t bitmap_reserved_pages;
    uint64_t bitmap_reserved_bytes;
    uint64_t kernel_physical_base;
    uint64_t kernel_physical_size;
    uint64_t hhdm_offset;
};

bool page_allocator_init(uint64_t hhdm_offset,
                         uint64_t kernel_physical_base,
                         uint64_t kernel_physical_size);
bool page_allocator_get_info(struct page_allocator_info *info);
bool phys_page_alloc(uint64_t *physical_address);
bool phys_page_free(uint64_t physical_address);
bool phys_pages_alloc(uint64_t page_count, uint64_t *physical_address);
bool phys_pages_free(uint64_t physical_address, uint64_t page_count);
bool phys_page_is_used(uint64_t physical_address);
void *pmm_phys_to_hhdm(uint64_t physical_address);

#endif
