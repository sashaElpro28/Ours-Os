#include "vmm.h"

#include "memory_map.h"
#include "page_allocator.h"
#include "../kernel/serial.h"

#include <stddef.h>

#define PAGE_ENTRIES 512u
#define PRESENT (1ull << 0)
#define WRITABLE (1ull << 1)
#define HUGE_PAGE (1ull << 7)
#define OWNED_TABLE_CAPACITY 512u

struct vmm_state {
    uint64_t *root;
    uint64_t root_physical;
    uint64_t hhdm_offset;
    uint64_t physical_address_mask;
    uint64_t owned_tables[OWNED_TABLE_CAPACITY];
    uint64_t owned_count;
    bool initialized;
};

static struct vmm_state state;

static bool canonical(uint64_t address) {
    const uint64_t upper = address >> 48;
    return ((address >> 47) & 1u) != 0u ? upper == 0xffffu : upper == 0u;
}

static bool add_overflows(uint64_t a, uint64_t b) {
    return a > UINT64_MAX - b;
}

static bool hhdm_type(uint64_t type) {
    return type == LIMINE_MEMMAP_USABLE ||
        type == LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE ||
        type == LIMINE_MEMMAP_EXECUTABLE_AND_MODULES ||
        type == LIMINE_MEMMAP_FRAMEBUFFER;
}

/* Limine base revision 3 maps these memory-map types in the HHDM. */
static void *mapped_physical_page(uint64_t physical) {
    if ((physical & 0xfffu) != 0u || add_overflows(physical, 4096u)) {
        return 0;
    }
    const struct limine_memmap_response *map = memory_map_get_response();
    if (map == 0) {
        return 0;
    }
    const uint64_t end = physical + 4096u;
    bool mapped = false;
    for (uint64_t i = 0; i < map->entry_count; ++i) {
        const struct limine_memmap_entry *entry = map->entries[i];
        if (hhdm_type(entry->type) && physical >= entry->base &&
            end <= entry->base + entry->length) {
            mapped = true;
            break;
        }
    }
    if (!mapped || add_overflows(state.hhdm_offset, physical)) {
        return 0;
    }
    const uint64_t virtual_address = state.hhdm_offset + physical;
    if (virtual_address > UINTPTR_MAX || !canonical(virtual_address)) {
        return 0;
    }
    return (void *)(uintptr_t)virtual_address;
}

static bool cpu_physical_mask(uint64_t *mask) {
    uint32_t eax, ebx, ecx, edx;
    uint32_t max_extended;
    __asm__ volatile("cpuid" : "=a"(max_extended), "=b"(ebx), "=c"(ecx), "=d"(edx)
                     : "a"(0x80000000u), "c"(0u));
    if (max_extended < 0x80000008u) {
        return false;
    }
    __asm__ volatile("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
                     : "a"(0x80000008u), "c"(0u));
    const uint32_t bits = eax & 0xffu;
    if (bits < 36u || bits > 52u) {
        return false;
    }
    *mask = ((1ull << bits) - 1ull) & ~0xfffull;
    return true;
}

static bool allocate_table(uint64_t **table, uint64_t *physical) {
    if (state.owned_count >= OWNED_TABLE_CAPACITY ||
        !phys_page_alloc(physical)) {
        return false;
    }
    uint64_t *pointer = mapped_physical_page(*physical);
    if (pointer == 0) {
        (void)phys_page_free(*physical);
        return false;
    }
    for (uint64_t i = 0; i < PAGE_ENTRIES; ++i) {
        pointer[i] = 0u;
    }
    state.owned_tables[state.owned_count++] = *physical;
    *table = pointer;
    return true;
}

static bool owned_table(uint64_t physical) {
    for (uint64_t i = 0; i < state.owned_count; ++i) {
        if (state.owned_tables[i] == physical) {
            return true;
        }
    }
    return false;
}

static void forget_owned_table(uint64_t physical) {
    for (uint64_t i = 0; i < state.owned_count; ++i) {
        if (state.owned_tables[i] == physical) {
            state.owned_tables[i] = state.owned_tables[--state.owned_count];
            (void)phys_page_free(physical);
            return;
        }
    }
}

static uint16_t index_at(uint64_t address, unsigned shift) {
    return (uint16_t)((address >> shift) & 0x1ffu);
}

static bool table_empty(const uint64_t *table) {
    for (uint64_t i = 0; i < PAGE_ENTRIES; ++i) {
        if ((table[i] & PRESENT) != 0u) {
            return false;
        }
    }
    return true;
}

static bool map_page(uint64_t virtual_address, uint64_t physical_address) {
    if (!canonical(virtual_address) ||
        (virtual_address & 0xfffu) != 0u ||
        (physical_address & 0xfffu) != 0u ||
        (physical_address & ~state.physical_address_mask) != 0u ||
        !memory_map_page_is_usable(physical_address / 4096u)) {
        return false;
    }

    uint64_t *tables[4] = { state.root, 0, 0, 0 };
    uint16_t indices[4] = {
        index_at(virtual_address, 39u), index_at(virtual_address, 30u),
        index_at(virtual_address, 21u), index_at(virtual_address, 12u)
    };
    uint64_t created[3] = {0};
    uint64_t created_count = 0;

    for (unsigned level = 0; level < 3u; ++level) {
        uint64_t entry = tables[level][indices[level]];
        if ((entry & PRESENT) != 0u) {
            if ((entry & HUGE_PAGE) != 0u) {
                return false;
            }
            tables[level + 1u] = mapped_physical_page(entry & state.physical_address_mask);
            if (tables[level + 1u] == 0) {
                return false;
            }
            continue;
        }

        uint64_t child_physical;
        if (!allocate_table(&tables[level + 1u], &child_physical)) {
            while (created_count != 0u) {
                const uint64_t phys = created[--created_count];
                /* Parent entries were installed only after successful allocation. */
                for (unsigned prior = 0; prior <= level; ++prior) {
                    if ((tables[prior][indices[prior]] & state.physical_address_mask) == phys) {
                        tables[prior][indices[prior]] = 0u;
                        break;
                    }
                }
                forget_owned_table(phys);
            }
            return false;
        }
        created[created_count++] = child_physical;
        tables[level][indices[level]] = child_physical | PRESENT | WRITABLE;
    }

    uint64_t *leaf = &tables[3][indices[3]];
    if ((*leaf & PRESENT) != 0u) {
        /* Remove newly-created empty ancestors when the mapping already exists. */
        for (int level = 2; level >= 0; --level) {
            const uint64_t child_phys = tables[level][indices[level]] & state.physical_address_mask;
            if (!owned_table(child_phys) || !table_empty(tables[level + 1])) break;
            tables[level][indices[level]] = 0u;
            forget_owned_table(child_phys);
        }
        return false;
    }
    *leaf = physical_address | PRESENT | WRITABLE;
    return true;
}

static bool translate(uint64_t virtual_address, uint64_t *physical_address) {
    if (!canonical(virtual_address) || physical_address == 0) {
        return false;
    }
    uint64_t *table = state.root;
    const unsigned shifts[4] = {39u, 30u, 21u, 12u};
    for (unsigned level = 0; level < 4u; ++level) {
        const uint64_t entry = table[index_at(virtual_address, shifts[level])];
        if ((entry & PRESENT) == 0u) return false;
        if (level != 3u) {
            if ((entry & HUGE_PAGE) != 0u) return false;
            table = mapped_physical_page(entry & state.physical_address_mask);
            if (table == 0) return false;
        } else {
            *physical_address = (entry & state.physical_address_mask) |
                (virtual_address & 0xfffu);
            return true;
        }
    }
    return false;
}

static bool unmap_page(uint64_t virtual_address, uint64_t *physical_address) {
    if (!canonical(virtual_address) || (virtual_address & 0xfffu) != 0u ||
        physical_address == 0) return false;
    uint64_t *tables[4] = { state.root, 0, 0, 0 };
    const uint16_t indices[4] = {
        index_at(virtual_address, 39u), index_at(virtual_address, 30u),
        index_at(virtual_address, 21u), index_at(virtual_address, 12u)
    };
    for (unsigned level = 0; level < 3u; ++level) {
        const uint64_t entry = tables[level][indices[level]];
        if ((entry & PRESENT) == 0u || (entry & HUGE_PAGE) != 0u) return false;
        tables[level + 1u] = mapped_physical_page(entry & state.physical_address_mask);
        if (tables[level + 1u] == 0) return false;
    }
    uint64_t *leaf = &tables[3][indices[3]];
    if ((*leaf & PRESENT) == 0u) return false;
    *physical_address = *leaf & state.physical_address_mask;
    *leaf = 0u;
    for (int level = 2; level >= 0; --level) {
        const uint64_t child_phys = tables[level][indices[level]] & state.physical_address_mask;
        if (!owned_table(child_phys) || !table_empty(tables[level + 1])) break;
        tables[level][indices[level]] = 0u;
        forget_owned_table(child_phys);
    }
    return true;
}

bool vmm_prepare(uint64_t hhdm_offset) {
    if (state.initialized || !canonical(hhdm_offset) || hhdm_offset == 0u) return false;
    uint64_t mask;
    if (!cpu_physical_mask(&mask)) return false;
    uint64_t cr0, cr3, cr4;
    __asm__ volatile("mov %%cr0, %0" : "=r"(cr0));
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
    if ((cr0 & (1ull << 31)) == 0u || (cr4 & (1ull << 5)) == 0u ||
        (cr4 & (1ull << 12)) != 0u) return false;

    state.hhdm_offset = hhdm_offset;
    state.physical_address_mask = mask;
    const uint64_t active_root_physical = cr3 & mask;
    uint64_t *active_root = mapped_physical_page(active_root_physical);
    if (active_root == 0) return false;
    if (!phys_page_alloc(&state.root_physical)) return false;
    state.root = mapped_physical_page(state.root_physical);
    if (state.root == 0) {
        (void)phys_page_free(state.root_physical);
        return false;
    }
    for (uint64_t i = 0; i < PAGE_ENTRIES; ++i) state.root[i] = active_root[i];
    state.initialized = true;
    return true;
}

bool vmm_self_test(void) {
    if (!state.initialized) { serial_log(SERIAL_LOG_ERROR, "VMM test: state not initialized"); return false; }
    struct page_allocator_info before, after;
    if (!page_allocator_get_info(&before)) { serial_log(SERIAL_LOG_ERROR, "VMM test: PMM stats unavailable"); return false; }

    uint16_t pml4_slot = 256u;
    while (pml4_slot < 511u && state.root[pml4_slot] != 0u) ++pml4_slot;
    if (pml4_slot == 511u) { serial_log(SERIAL_LOG_ERROR, "VMM test: no empty upper PML4 slot"); return false; }
    uint64_t virtual_address = ((uint64_t)pml4_slot << 39) | 0x12345000u;
    virtual_address |= 0xffff000000000000ull;

    uint64_t backing_page;
    if (!phys_page_alloc(&backing_page)) { serial_log(SERIAL_LOG_ERROR, "VMM test: no backing page"); return false; }
    uint64_t translated = UINT64_MAX, removed = UINT64_MAX;
    bool passed = map_page(virtual_address, backing_page);
    if (!passed) serial_log(SERIAL_LOG_ERROR, "VMM test: map failed");
    if (passed) {
        passed = translate(virtual_address + 0x321u, &translated) &&
            translated == backing_page + 0x321u;
        if (!passed) serial_log(SERIAL_LOG_ERROR, "VMM test: translation failed");
    }
    if (passed) {
        passed = !map_page(virtual_address, backing_page);
        if (!passed) serial_log(SERIAL_LOG_ERROR, "VMM test: duplicate mapping accepted");
    }
    if (passed) {
        passed = !translate(0x12345000u, &translated);
        if (!passed) serial_log(SERIAL_LOG_ERROR, "VMM test: absent address translated");
    }
    if (passed) {
        passed = unmap_page(virtual_address, &removed) && removed == backing_page;
        if (!passed) serial_log(SERIAL_LOG_ERROR, "VMM test: unmap failed");
    }
    if (passed) {
        passed = !translate(virtual_address, &translated) &&
            !unmap_page(virtual_address, &removed);
        if (!passed) serial_log(SERIAL_LOG_ERROR, "VMM test: unmap left mapping present");
    }

    /* A failed assertion must not strand the test mapping or pages. */
    if (state.root[pml4_slot] != 0u) {
        uint64_t ignored;
        (void)unmap_page(virtual_address, &ignored);
    }
    for (uint64_t i = 0; i < state.owned_count; ) {
        const uint64_t owned = state.owned_tables[i];
        forget_owned_table(owned);
    }
    const bool backing_owned = phys_page_is_used(backing_page);
    const bool backing_released = backing_owned && phys_page_free(backing_page);
    const bool root_released = phys_page_free(state.root_physical);
    const bool stats_valid = page_allocator_get_info(&after) &&
        before.free_pages != UINT64_MAX && after.free_pages == before.free_pages + 1u;
    if (!backing_released || !root_released || !stats_valid) {
        serial_log(SERIAL_LOG_ERROR, "VMM test: cleanup or PMM accounting failed");
        return false;
    }
    state.root = 0;
    state.root_physical = 0;
    state.initialized = false;
    return passed;
}
