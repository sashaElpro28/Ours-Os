/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_KERNEL_SERIAL_H
#define OUR_OS_KERNEL_SERIAL_H

#include <stdbool.h>
#include <stdint.h>

enum serial_log_level {
    SERIAL_LOG_DEBUG,
    SERIAL_LOG_INFO,
    SERIAL_LOG_WARN,
    SERIAL_LOG_ERROR
};

bool serial_init(void);
void serial_write(const char *text);
void serial_write_line(const char *text);
void serial_write_n(const char *text, uint64_t length);
void serial_write_u64(uint64_t value);
void serial_write_hex64(uint64_t value);
void serial_log(enum serial_log_level level, const char *message);

#endif
