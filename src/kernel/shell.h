/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_KERNEL_SHELL_H
#define OUR_OS_KERNEL_SHELL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SHELL_MAX_LINE 64u

/* Lance le shell interactif (ne retourne jamais). */
__attribute__((noreturn)) void shell_start(void);

#endif
