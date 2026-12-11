/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_KERNEL_PANIC_H
#define OUR_OS_KERNEL_PANIC_H

#include <stdint.h>

__attribute__((noreturn)) void kernel_panic(const char *reason);
__attribute__((noreturn)) void kernel_exception_panic(uint64_t vector);

#endif
