/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_MM_VMM_H
#define OUR_OS_MM_VMM_H

#include <stdbool.h>
#include <stdint.h>

#define VMM_MAP_WRITABLE (1u << 0)
#define VMM_MAP_USER (1u << 1)
#define VMM_MAP_EXECUTABLE (1u << 2)

/* Build a hierarchy fully owned by OurOS. It stays inactive in CR3; the
   self-test only verifies the readiness gate for a future switch. */
bool vmm_prepare(uint64_t hhdm_offset);
bool vmm_self_test(uint64_t kernel_virtual, uint64_t kernel_physical,
                   uint64_t limine_virtual, uint64_t stack_virtual);
bool vmm_get_inactive_root(uint64_t *root_physical, uint64_t *owned_table_pages);

/* Switch CR3 to the owned page-table root. Returns the previous CR3 value. */
uint64_t vmm_activate(void);

/* Check whether CR3 currently points at the owned root. */
bool vmm_is_active(void);

#endif
