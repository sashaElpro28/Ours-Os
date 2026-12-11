/* SPDX-License-Identifier: GPL-2.0-only */

#include "serial.h"

#include "../arch/x86_64/cpu.h"

#include <stdint.h>

#define COM1 0x3f8u
#define SERIAL_TIMEOUT 1000000u

static bool serial_ready;

static bool serial_wait_transmit(void) {
    for (uint32_t attempt = 0; attempt < SERIAL_TIMEOUT; ++attempt) {
        if ((cpu_in8((uint16_t)(COM1 + 5u)) & 0x20u) != 0u) {
            return true;
        }
    }
    return false;
}

bool serial_init(void) {
    cpu_out8((uint16_t)(COM1 + 1u), 0x00u); /* Disable interrupts. */
    cpu_out8((uint16_t)(COM1 + 3u), 0x80u); /* Enable divisor latch. */
    cpu_out8((uint16_t)(COM1 + 0u), 0x01u); /* 115200 baud. */
    cpu_out8((uint16_t)(COM1 + 1u), 0x00u);
    cpu_out8((uint16_t)(COM1 + 3u), 0x03u); /* 8 data bits, no parity, 1 stop. */
    cpu_out8((uint16_t)(COM1 + 2u), 0xc7u); /* Enable and clear FIFO. */
    cpu_out8((uint16_t)(COM1 + 4u), 0x0bu); /* DTR, RTS, OUT2. */

    serial_ready = serial_wait_transmit();
    return serial_ready;
}

void serial_write(const char *text) {
    if (!serial_ready || text == 0) {
        return;
    }

    while (*text != '\0') {
        if (*text == '\n' && !serial_wait_transmit()) {
            return;
        }
        if (*text == '\n') {
            cpu_out8((uint16_t)COM1, (uint8_t)'\r');
        }
        if (!serial_wait_transmit()) {
            return;
        }
        cpu_out8((uint16_t)COM1, (uint8_t)*text++);
    }
}

void serial_write_line(const char *text) {
    serial_write(text);
    serial_write("\n");
}

void serial_write_u64(uint64_t value) {
    char digits[20];
    uint32_t length = 0;

    do {
        digits[length++] = (char)('0' + (value % 10u));
        value /= 10u;
    } while (value != 0u && length < sizeof(digits));

    while (length != 0u) {
        const char character[2] = { digits[--length], '\0' };
        serial_write(character);
    }
}

void serial_write_hex64(uint64_t value) {
    static const char digits[] = "0123456789abcdef";
    char text[19] = "0x0000000000000000";

    for (uint32_t index = 0; index < 16u; ++index) {
        const uint32_t shift = (15u - index) * 4u;
        text[2u + index] = digits[(value >> shift) & 0xfu];
    }
    serial_write(text);
}

void serial_write_n(const char *text, uint64_t length) {
    if (!serial_ready || text == 0 || length == 0u) {
        return;
    }

    for (uint64_t i = 0; i < length; ++i) {
        if (text[i] == '\n') {
            if (!serial_wait_transmit()) {
                return;
            }
            cpu_out8((uint16_t)COM1, (uint8_t)'\r');
        }
        if (!serial_wait_transmit()) {
            return;
        }
        cpu_out8((uint16_t)COM1, (uint8_t)text[i]);
    }
}

void serial_log(enum serial_log_level level, const char *message) {
    static const char *const names[] = { "DEBUG", "INFO", "WARN", "ERROR" };
    const uint32_t level_index = (uint32_t)level;
    const char *name = level_index < (sizeof(names) / sizeof(names[0]))
        ? names[level_index]
        : "UNKNOWN";

    serial_write("[");
    serial_write(name);
    serial_write("] ");
    serial_write_line(message != 0 ? message : "(null)");
}
