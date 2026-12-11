/* SPDX-License-Identifier: GPL-2.0-only */

#include "vmm.h"

#include "memory_map.h"
#include "page_allocator.h"
#include "../kernel/serial.h"

#include <stddef.h>

#define PAGE_ENTRIES 512u
#define PRESENT (1ull << 0)
#define WRITABLE (1ull << 1)
#define USER_ACCESS (1ull << 2)
#define ACCESSED (1ull << 5)
#define DIRTY (1ull << 6)
#define HUGE_PAGE (1ull << 7)
#define NO_EXECUTE (1ull << 63)
#define OWNED_TABLE_CAPACITY 4096u

struct vmm_state {
    uint64_t *root;
    uint64_t *active_root;
    uint64_t root_physical;
    uint64_t active_root_physical;
    uint64_t hhdm_offset;
    uint64_t physical_address_mask;
    bool nx_available;
    bool nxe_enabled;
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
    if ((*physical & ~state.physical_address_mask) != 0u) {
        (void)phys_page_free(*physical);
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

static void release_owned_children(uint64_t *table, unsigned level) {
    if (level <= 1u) return;
    for (uint64_t i = 0; i < PAGE_ENTRIES; ++i) {
        const uint64_t entry = table[i];
        if ((entry & PRESENT) == 0u || (entry & HUGE_PAGE) != 0u) continue;
        const uint64_t child_physical = entry & state.physical_address_mask;
        if (!owned_table(child_physical)) continue;
        uint64_t *child = mapped_physical_page(child_physical);
        if (child != 0) release_owned_children(child, level - 1u);
        table[i] = 0u;
        forget_owned_table(child_physical);
    }
}

static bool clone_page_table(uint64_t source_physical, unsigned level,
                             const uint64_t *ancestors, unsigned ancestor_count,
                             uint64_t *target_physical) {
    if (level == 0u || level > 3u || target_physical == 0) return false;
    for (unsigned i = 0; i < ancestor_count; ++i) {
        if (ancestors[i] == source_physical) return false; /* Reject recursive/cyclic trees. */
    }
    uint64_t *source = mapped_physical_page(source_physical);
    uint64_t *target;
    if (source == 0 || !allocate_table(&target, target_physical)) return false;
    uint64_t next_ancestors[4];
    if (ancestor_count >= 4u) {
        release_owned_children(target, level);
        forget_owned_table(*target_physical);
        return false;
    }
    for (unsigned i = 0; i < ancestor_count; ++i) next_ancestors[i] = ancestors[i];
    next_ancestors[ancestor_count] = source_physical;

    for (uint64_t i = 0; i < PAGE_ENTRIES; ++i) {
        const uint64_t entry = source[i];
        target[i] = entry;
        if ((entry & PRESENT) == 0u || level == 1u || (entry & HUGE_PAGE) != 0u) continue;

        uint64_t child_physical;
        if (!clone_page_table(entry & state.physical_address_mask, level - 1u,
                              next_ancestors, ancestor_count + 1u, &child_physical)) {
            release_owned_children(target, level);
            forget_owned_table(*target_physical);
            return false;
        }
        target[i] = (entry & ~state.physical_address_mask) | child_physical;
    }
    return true;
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

static bool map_page(uint64_t virtual_address, uint64_t physical_address,
                     uint32_t flags) {
    if (!canonical(virtual_address) ||
        (virtual_address & 0xfffu) != 0u ||
        (physical_address & 0xfffu) != 0u ||
        (physical_address & ~state.physical_address_mask) != 0u ||
        (flags & ~(VMM_MAP_WRITABLE | VMM_MAP_USER | VMM_MAP_EXECUTABLE)) != 0u ||
        ((flags & VMM_MAP_EXECUTABLE) == 0u && !state.nxe_enabled) ||
        owned_table(physical_address) ||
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

    /* Existing Limine subtrees are shared with the active CR3: never edit them. */
    const uint64_t first_entry = tables[0][indices[0]];
    if ((first_entry & PRESENT) != 0u &&
        !owned_table(first_entry & state.physical_address_mask)) {
        return false;
    }

    for (unsigned level = 0; level < 3u; ++level) {
        uint64_t entry = tables[level][indices[level]];
        if ((entry & PRESENT) != 0u) {
            if ((entry & HUGE_PAGE) != 0u) {
                return false;
            }
            const uint64_t child_physical = entry & state.physical_address_mask;
            if (!owned_table(child_physical)) return false;
            tables[level + 1u] = mapped_physical_page(child_physical);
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
        tables[level][indices[level]] = child_physical | PRESENT | WRITABLE |
            ((flags & VMM_MAP_USER) != 0u ? USER_ACCESS : 0u);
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
    /* Commit parent permissions only after the leaf is known to be available. */
    if ((flags & VMM_MAP_USER) != 0u) {
        for (unsigned level = 0; level < 3u; ++level) {
            tables[level][indices[level]] |= USER_ACCESS;
        }
    }
    *leaf = physical_address | PRESENT |
        ((flags & VMM_MAP_WRITABLE) != 0u ? WRITABLE : 0u) |
        ((flags & VMM_MAP_USER) != 0u ? USER_ACCESS : 0u) |
        ((flags & VMM_MAP_EXECUTABLE) != 0u ? 0u : NO_EXECUTE);
    return true;
}

static bool translate_root(uint64_t *root, uint64_t virtual_address,
                           uint64_t *physical_address) {
    if (root == 0 || !canonical(virtual_address) || physical_address == 0) {
        return false;
    }
    uint64_t *table = root;
    const unsigned shifts[4] = {39u, 30u, 21u, 12u};
    for (unsigned level = 0; level < 4u; ++level) {
        const uint64_t entry = table[index_at(virtual_address, shifts[level])];
        if ((entry & PRESENT) == 0u) return false;
        if (level != 3u) {
            if ((entry & HUGE_PAGE) != 0u) {
                if (level == 1u) {
                    *physical_address = (entry & state.physical_address_mask &
                        ~((1ull << 30) - 1ull)) | (virtual_address & ((1ull << 30) - 1ull));
                    return true;
                }
                if (level == 2u) {
                    *physical_address = (entry & state.physical_address_mask &
                        ~((1ull << 21) - 1ull)) | (virtual_address & ((1ull << 21) - 1ull));
                    return true;
                }
                return false;
            }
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

static bool translate(uint64_t virtual_address, uint64_t *physical_address) {
    return translate_root(state.root, virtual_address, physical_address);
}

struct descriptor_table_register {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

static bool descriptor_range_preserved(uint64_t base, uint16_t limit) {
    if (!canonical(base) || add_overflows(base, (uint64_t)limit)) return false;
    const uint64_t end = base + (uint64_t)limit;
    const uint64_t first_page = base & ~0xfffull;
    const uint64_t last_page = end & ~0xfffull;
    for (uint64_t page = first_page;; page += 4096u) {
        uint64_t active_physical, clone_physical;
        if (!translate_root(state.active_root, page, &active_physical) ||
            !translate(page, &clone_physical) ||
            active_physical != clone_physical) {
            return false;
        }
        if (page == last_page) break;
    }
    return true;
}

static bool descriptor_tables_preserved(void) {
    struct descriptor_table_register idtr, gdtr;
    __asm__ volatile("sidt %0" : "=m"(idtr));
    __asm__ volatile("sgdt %0" : "=m"(gdtr));
    return idtr.limit >= 0x1ffu &&
        descriptor_range_preserved(idtr.base, idtr.limit) &&
        descriptor_range_preserved(gdtr.base, gdtr.limit);
}

static uint64_t read_cr3(void) {
    uint64_t cr3;
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    return cr3;
}

static bool interrupts_disabled(void) {
    uint64_t flags;
    __asm__ volatile("pushfq\n\tpopq %0" : "=r"(flags) : : "memory");
    return (flags & (1ull << 9)) == 0u;
}

static void invalidate_tlb_page(uint64_t virtual_address) {
    __asm__ volatile("invlpg (%0)" : : "r"(virtual_address) : "memory");
}

static bool cr3_unchanged(void) {
    return (read_cr3() & state.physical_address_mask) == state.active_root_physical;
}

/*
 * Readiness gate for a future CR3 switch. It is verified, but never acted
 * upon in this milestone: the owned root stays inactive. Interrupts must stay
 * off so no maskable IRQ can land inside a future transition, PCID/LA57
 * change CR3 semantics, and CR3 must still point at Limine's root. Fault-time
 * recovery inside the transition window is not guaranteed, which is why the
 * switch itself is refused (see docs/CR3_SWITCH.md).
 */
static bool cr3_switch_readiness(void) {
    uint64_t cr0, cr4;
    __asm__ volatile("mov %%cr0, %0" : "=r"(cr0));
    __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
    return interrupts_disabled() &&
        (cr0 & (1ull << 31)) != 0u &&
        (cr4 & (1ull << 5)) != 0u &&
        (cr4 & (1ull << 12)) == 0u &&
        (cr4 & (1ull << 17)) == 0u &&
        cr3_unchanged();
}

/* Compare mappings while tolerating accessed/dirty bits maintained by the CPU. */
static bool tables_equivalent(uint64_t *active, uint64_t *owned, unsigned level) {
    if (active == 0 || owned == 0 || level == 0u || level > 4u) return false;
    for (uint64_t i = 0; i < PAGE_ENTRIES; ++i) {
        const uint64_t a = active[i] & ~(ACCESSED | DIRTY);
        const uint64_t b = owned[i] & ~(ACCESSED | DIRTY);
        if ((a & PRESENT) != (b & PRESENT)) return false;
        if ((a & PRESENT) == 0u) continue;
        if ((a & HUGE_PAGE) != (b & HUGE_PAGE)) return false;
        if (level == 1u || (a & HUGE_PAGE) != 0u) {
            if (a != b) return false;
            continue;
        }
        if ((a & ~state.physical_address_mask) !=
            (b & ~state.physical_address_mask)) return false;
        uint64_t *active_child = mapped_physical_page(a & state.physical_address_mask);
        uint64_t *owned_child = mapped_physical_page(b & state.physical_address_mask);
        if (active_child == 0 || owned_child == 0) return false;
        if (!tables_equivalent(active_child, owned_child, level - 1u)) return false;
    }
    return true;
}

static bool validate_owned_hierarchy(uint64_t *table, unsigned level,
                                     uint64_t *reachable_tables) {
    if (table == 0 || reachable_tables == 0 || level == 0u || level > 4u) return false;
    if (level == 4u) {
        if (table != state.root || !owned_table(state.root_physical) ||
            !phys_page_is_used(state.root_physical)) return false;
        ++*reachable_tables;
    }
    if (level == 1u) return true;
    for (uint64_t i = 0; i < PAGE_ENTRIES; ++i) {
        const uint64_t entry = table[i];
        if ((entry & PRESENT) == 0u || (entry & HUGE_PAGE) != 0u) continue;
        const uint64_t child_physical = entry & state.physical_address_mask;
        if (!owned_table(child_physical) || !phys_page_is_used(child_physical)) return false;
        uint64_t *child = mapped_physical_page(child_physical);
        if (child == 0) return false;
        ++*reachable_tables;
        if (!validate_owned_hierarchy(child, level - 1u, reachable_tables)) return false;
    }
    return true;
}

static bool unmap_page(uint64_t virtual_address, uint64_t *physical_address) {
    if (!canonical(virtual_address) || (virtual_address & 0xfffu) != 0u ||
        physical_address == 0) return false;
    uint64_t *tables[4] = { state.root, 0, 0, 0 };
    const uint16_t indices[4] = {
        index_at(virtual_address, 39u), index_at(virtual_address, 30u),
        index_at(virtual_address, 21u), index_at(virtual_address, 12u)
    };
    const uint64_t first_entry = tables[0][indices[0]];
    if ((first_entry & PRESENT) == 0u ||
        !owned_table(first_entry & state.physical_address_mask)) {
        return false; /* Never unmap Limine's shared mappings. */
    }
    for (unsigned level = 0; level < 3u; ++level) {
        const uint64_t entry = tables[level][indices[level]];
        if ((entry & PRESENT) == 0u || (entry & HUGE_PAGE) != 0u) return false;
        const uint64_t child_physical = entry & state.physical_address_mask;
        if (!owned_table(child_physical)) return false;
        tables[level + 1u] = mapped_physical_page(child_physical);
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
    uint32_t eax, ebx, ecx, edx, max_extended;
    __asm__ volatile("cpuid" : "=a"(max_extended), "=b"(ebx), "=c"(ecx), "=d"(edx)
                     : "a"(0x80000000u), "c"(0u));
    if (max_extended >= 0x80000001u) {
        __asm__ volatile("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
                         : "a"(0x80000001u), "c"(0u));
        state.nx_available = (edx & (1u << 20)) != 0u;
    }
    if (state.nx_available) {
        uint32_t efer_low, efer_high;
        __asm__ volatile("rdmsr" : "=a"(efer_low), "=d"(efer_high)
                         : "c"(0xc0000080u));
        state.nxe_enabled = (efer_high & (1u << 11)) != 0u;
    }
    uint64_t cr0, cr3, cr4;
    __asm__ volatile("mov %%cr0, %0" : "=r"(cr0));
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
    if ((cr0 & (1ull << 31)) == 0u || (cr4 & (1ull << 5)) == 0u ||
        (cr4 & (1ull << 12)) != 0u || (cr4 & (1ull << 17)) != 0u) return false;

    state.hhdm_offset = hhdm_offset;
    state.physical_address_mask = mask;
    const uint64_t active_root_physical = cr3 & mask;
    uint64_t *active_root = mapped_physical_page(active_root_physical);
    if (active_root == 0) return false;
    if (!allocate_table(&state.root, &state.root_physical)) return false;
    for (uint64_t i = 0; i < PAGE_ENTRIES; ++i) {
        const uint64_t entry = active_root[i];
        state.root[i] = entry;
        if ((entry & PRESENT) == 0u) continue;
        if ((entry & HUGE_PAGE) != 0u) {
            release_owned_children(state.root, 4u);
            forget_owned_table(state.root_physical);
            state.root = 0;
            state.root_physical = 0;
            return false;
        }
        uint64_t ancestors[1] = { active_root_physical };
        uint64_t child_physical;
        if (!clone_page_table(entry & state.physical_address_mask, 3u,
                              ancestors, 1u, &child_physical)) {
            release_owned_children(state.root, 4u);
            forget_owned_table(state.root_physical);
            state.root = 0;
            state.root_physical = 0;
            return false;
        }
        state.root[i] = (entry & ~state.physical_address_mask) | child_physical;
    }
    state.active_root = active_root;
    state.active_root_physical = active_root_physical;
    state.initialized = true;
    return true;
}

bool vmm_self_test(uint64_t kernel_virtual, uint64_t kernel_physical,
                   uint64_t limine_virtual, uint64_t stack_virtual) {
    if (!state.initialized) { serial_log(SERIAL_LOG_ERROR, "VMM test: state not initialized"); return false; }
    uint64_t reachable_tables = 0u;
    if (!validate_owned_hierarchy(state.root, 4u, &reachable_tables) ||
        reachable_tables != state.owned_count) {
        serial_log(SERIAL_LOG_ERROR, "VMM test: page-table ownership tree is incomplete");
        return false;
    }
    struct page_allocator_info before, after;
    if (!page_allocator_get_info(&before)) { serial_log(SERIAL_LOG_ERROR, "VMM test: PMM stats unavailable"); return false; }

    uint64_t active_physical, clone_physical;
    if (!translate_root(state.active_root, kernel_virtual, &active_physical) ||
        active_physical != kernel_physical ||
        !translate(kernel_virtual, &clone_physical) || clone_physical != active_physical ||
        !translate_root(state.active_root, limine_virtual, &active_physical) ||
        !translate(limine_virtual, &clone_physical) || clone_physical != active_physical ||
        !translate_root(state.active_root, stack_virtual, &active_physical) ||
        !translate(stack_virtual, &clone_physical) || clone_physical != active_physical) {
        serial_log(SERIAL_LOG_ERROR, "VMM test: kernel, Limine, or stack mapping was not preserved");
        return false;
    }
    if (add_overflows(before.hhdm_offset, before.bitmap_physical_address)) {
        return false;
    }
    const uint64_t bitmap_hhdm = before.hhdm_offset + before.bitmap_physical_address;
    if (!translate_root(state.active_root, bitmap_hhdm, &active_physical) ||
        active_physical != before.bitmap_physical_address ||
        !translate(bitmap_hhdm, &clone_physical) || clone_physical != active_physical) {
        serial_log(SERIAL_LOG_ERROR, "VMM test: HHDM mapping was not preserved");
        return false;
    }
    if (!descriptor_tables_preserved()) {
        serial_log(SERIAL_LOG_ERROR, "VMM test: IDT or GDT mapping was not preserved");
        return false;
    }

    uint16_t pml4_slot = 256u;
    while (pml4_slot < 511u && state.root[pml4_slot] != 0u) ++pml4_slot;
    if (pml4_slot == 511u) { serial_log(SERIAL_LOG_ERROR, "VMM test: no empty upper PML4 slot"); return false; }
    uint64_t virtual_address = ((uint64_t)pml4_slot << 39) | 0x12345000u;
    virtual_address |= 0xffff000000000000ull;

    uint64_t backing_page;
    if (!phys_page_alloc(&backing_page)) { serial_log(SERIAL_LOG_ERROR, "VMM test: no backing page"); return false; }
    uint64_t translated = UINT64_MAX, removed = UINT64_MAX;
    const uint32_t mapping_flags = VMM_MAP_WRITABLE | VMM_MAP_USER |
        (state.nxe_enabled ? 0u : VMM_MAP_EXECUTABLE);
    /* Find an absent address below an inherited PML4 entry and prove it is immutable. */
    const uint16_t shared_slot = (uint16_t)((kernel_virtual >> 39) & 0x1ffu);
    uint64_t shared_candidate = 0u;
    bool found_shared_hole = false;
    for (uint64_t offset = 0; offset < (1ull << 39); offset += (1ull << 30)) {
        const uint64_t candidate = (kernel_virtual & ~((1ull << 39) - 1ull)) + offset;
        if (((candidate >> 39) & 0x1ffu) != shared_slot ||
            !canonical(candidate) || (candidate & 0xfffu) != 0u) continue;
        if (!translate(candidate, &translated)) {
            shared_candidate = candidate;
            found_shared_hole = true;
            break;
        }
    }
    if (!found_shared_hole ||
        translate_root(state.active_root, shared_candidate, &translated) ||
        !map_page(shared_candidate, backing_page, VMM_MAP_EXECUTABLE) ||
        !translate(shared_candidate, &translated) || translated != backing_page ||
        translate_root(state.active_root, shared_candidate, &translated) ||
        !unmap_page(shared_candidate, &removed) || removed != backing_page ||
        translate(shared_candidate, &translated) ||
        !translate_root(state.active_root, kernel_virtual, &translated) ||
        translated != kernel_physical) {
        serial_log(SERIAL_LOG_ERROR, "VMM test: independent root altered an active mapping");
        (void)phys_page_free(backing_page);
        return false;
    }
    bool passed = map_page(virtual_address, backing_page, mapping_flags);
    if (!passed) serial_log(SERIAL_LOG_ERROR, "VMM test: map failed");
    if (passed) {
        passed = translate(virtual_address + 0x321u, &translated) &&
            translated == backing_page + 0x321u;
        if (!passed) serial_log(SERIAL_LOG_ERROR, "VMM test: translation failed");
    }
    if (passed) {
        passed = !map_page(virtual_address, backing_page, mapping_flags);
        if (!passed) serial_log(SERIAL_LOG_ERROR, "VMM test: duplicate mapping accepted");
    }
    if (passed) {
        uint64_t *pml4 = state.root;
        uint64_t *pdpt = mapped_physical_page(pml4[index_at(virtual_address, 39u)] & state.physical_address_mask);
        uint64_t *pd = pdpt == 0 ? 0 : mapped_physical_page(pdpt[index_at(virtual_address, 30u)] & state.physical_address_mask);
        uint64_t *pt = pd == 0 ? 0 : mapped_physical_page(pd[index_at(virtual_address, 21u)] & state.physical_address_mask);
        const uint64_t pte = pt == 0 ? 0 : pt[index_at(virtual_address, 12u)];
        const uint64_t expected_leaf_flags = PRESENT | WRITABLE | USER_ACCESS |
            (state.nxe_enabled ? NO_EXECUTE : 0u);
        passed = pdpt != 0 && pd != 0 && pt != 0 &&
            (pml4[index_at(virtual_address, 39u)] & USER_ACCESS) != 0u &&
            (pdpt[index_at(virtual_address, 30u)] & USER_ACCESS) != 0u &&
            (pd[index_at(virtual_address, 21u)] & USER_ACCESS) != 0u &&
            (pte & (PRESENT | WRITABLE | USER_ACCESS | NO_EXECUTE)) == expected_leaf_flags;
        if (!passed) serial_log(SERIAL_LOG_ERROR, "VMM test: RW/US/NX permissions were not encoded correctly");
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
        const uint32_t readonly_flags = VMM_MAP_USER | VMM_MAP_EXECUTABLE;
        passed = map_page(virtual_address, backing_page, readonly_flags);
        if (passed) {
            uint64_t *pml4 = state.root;
            uint64_t *pdpt = mapped_physical_page(pml4[index_at(virtual_address, 39u)] & state.physical_address_mask);
            uint64_t *pd = pdpt == 0 ? 0 : mapped_physical_page(pdpt[index_at(virtual_address, 30u)] & state.physical_address_mask);
            uint64_t *pt = pd == 0 ? 0 : mapped_physical_page(pd[index_at(virtual_address, 21u)] & state.physical_address_mask);
            const uint64_t pte = pt == 0 ? 0 : pt[index_at(virtual_address, 12u)];
            passed = translate(virtual_address, &translated) && translated == backing_page &&
                pt != 0 && (pte & (PRESENT | WRITABLE | USER_ACCESS | NO_EXECUTE)) ==
                    (PRESENT | USER_ACCESS);
        }
        if (!passed) serial_log(SERIAL_LOG_ERROR, "VMM test: read-only executable permissions failed");
        uint64_t ignored;
        if (state.root[pml4_slot] != 0u) (void)unmap_page(virtual_address, &ignored);
    }
    if (passed) {
        passed = !translate(virtual_address, &translated) &&
            !unmap_page(virtual_address, &removed);
        if (!passed) serial_log(SERIAL_LOG_ERROR, "VMM test: unmap left mapping present");
    }
    if (passed) {
        passed = !map_page(virtual_address, state.root_physical, mapping_flags);
        if (!passed) serial_log(SERIAL_LOG_ERROR, "VMM test: page-table page accepted as a leaf mapping");
    }

    /* A failed assertion must not strand the test mapping or pages. */
    if (state.root[pml4_slot] != 0u) {
        uint64_t ignored;
        (void)unmap_page(virtual_address, &ignored);
    }
    const bool backing_owned = phys_page_is_used(backing_page);
    const bool backing_released = backing_owned && phys_page_free(backing_page);
    const bool stats_valid = page_allocator_get_info(&after) &&
        after.free_pages == before.free_pages && state.owned_count == reachable_tables;
    if (!backing_released || !stats_valid) {
        serial_log(SERIAL_LOG_ERROR, "VMM test: cleanup or PMM accounting failed");
        return false;
    }
    invalidate_tlb_page(kernel_virtual);
    invalidate_tlb_page(virtual_address);
    uint64_t final_tables = 0u;
    if (!validate_owned_hierarchy(state.root, 4u, &final_tables) ||
        final_tables != reachable_tables ||
        !tables_equivalent(state.active_root, state.root, 4u) ||
        !descriptor_tables_preserved() ||
        !cr3_switch_readiness()) {
        serial_log(SERIAL_LOG_ERROR, "VMM test: CR3 switch readiness checks failed");
        return false;
    }
    return passed;
}

bool vmm_get_inactive_root(uint64_t *root_physical, uint64_t *owned_table_pages) {
    if (!state.initialized || root_physical == 0 || owned_table_pages == 0) return false;
    *root_physical = state.root_physical;
    *owned_table_pages = state.owned_count;
    return true;
}

uint64_t vmm_activate(void) {
    if (!state.initialized) {
        return 0u;
    }

    uint64_t previous_cr3 = read_cr3();

    /* Interruptions déjà désactivées par l'appelant (kernel_main les gère). */
    __asm__ volatile ("mov %0, %%cr3" : : "r"(state.root_physical) : "memory");

    state.active_root = state.root;
    state.active_root_physical = state.root_physical;

    return previous_cr3;
}

bool vmm_is_active(void) {
    return state.initialized &&
        (read_cr3() & state.physical_address_mask) == state.active_root_physical;
}
