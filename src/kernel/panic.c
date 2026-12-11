/* SPDX-License-Identifier: GPL-2.0-only */

#include "panic.h"

#include "../arch/x86_64/cpu.h"
#include "serial.h"

static const char *exception_name(uint64_t vector) {
    static const char *const names[32] = {
        "divide error", "debug", "non-maskable interrupt", "breakpoint",
        "overflow", "bound range exceeded", "invalid opcode", "device unavailable",
        "double fault", "coprocessor segment overrun", "invalid TSS", "segment not present",
        "stack-segment fault", "general protection fault", "page fault", "reserved",
        "x87 floating-point exception", "alignment check", "machine check", "SIMD floating-point exception",
        "virtualization exception", "control-protection exception", "reserved", "reserved",
        "reserved", "reserved", "reserved", "reserved", "hypervisor injection exception",
        "VMM communication exception", "security exception", "reserved"
    };
    return vector < 32u ? names[vector] : "unknown exception";
}

__attribute__((noreturn)) void kernel_exception_panic(uint64_t vector) {
    static const char digits[] = "0123456789abcdef";
    char number[3] = { digits[(vector >> 4) & 0xfu], digits[vector & 0xfu], '\0' };
    serial_write("[PANIC] CPU exception: ");
    serial_write_line(exception_name(vector));
    serial_write("[PANIC] vector: 0x");
    serial_write_line(number);
    kernel_panic("CPU exception cannot be recovered");
}

__attribute__((noreturn)) void kernel_panic(const char *reason) {
    cpu_disable_interrupts();
    serial_write_line("");
    serial_write_line("[PANIC] unrecoverable kernel error");
    serial_write("[PANIC] reason: ");
    serial_write_line(reason != 0 ? reason : "unspecified");
    serial_write_line("[PANIC] system halted");

    for (;;) {
        cpu_halt();
    }
}
