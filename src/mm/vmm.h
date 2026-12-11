#ifndef OUR_OS_MM_VMM_H
#define OUR_OS_MM_VMM_H

#include <stdbool.h>
#include <stdint.h>

/* Prepare an inactive clone of Limine's four-level root; never loads CR3. */
bool vmm_prepare(uint64_t hhdm_offset);
bool vmm_self_test(void);

#endif
