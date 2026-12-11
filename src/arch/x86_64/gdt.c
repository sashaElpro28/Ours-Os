/* SPDX-License-Identifier: GPL-2.0-only */

#include "gdt.h"
#include "../x86_64/cpu.h"

#include <stdint.h>

/* Structure GDTR (10 octets : limite 16 bits + base 64 bits). */
struct gdt_register {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

/* Structure TSS 64 bits. */
struct tss64 {
    uint32_t reserved0;
    uint64_t rsp0;
    uint64_t rsp1;
    uint64_t rsp2;
    uint64_t reserved1;
    uint64_t ist1;
    uint64_t ist2;
    uint64_t ist3;
    uint64_t ist4;
    uint64_t ist5;
    uint64_t ist6;
    uint64_t ist7;
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iomap_base;
} __attribute__((packed));

extern struct gdt_register gdt_pointer[];
extern struct tss64 tss[];

static volatile struct tss64 *tss_ptr = (volatile struct tss64 *)tss;

bool gdt_init(void) {
    /* Charge le GDT. */
    __asm__ volatile ("lgdt %0" : : "m"(*gdt_pointer) : "memory");

    /* Recharge les registres de segment. */
    __asm__ volatile (
        "movw $0x10, %%ax \n\t"
        "movw %%ax, %%ds   \n\t"
        "movw %%ax, %%es   \n\t"
        "movw %%ax, %%fs   \n\t"
        "movw %%ax, %%gs   \n\t"
        "movw %%ax, %%ss   \n\t"
        :
        :
        : "ax", "memory"
    );

    return true;
}

bool gdt_load_tss(uint16_t tss_selector, uint16_t rsp0, uint16_t rsp1, uint16_t rsp2) {
    tss_ptr->rsp0 = rsp0;
    tss_ptr->rsp1 = rsp1;
    tss_ptr->rsp2 = rsp2;

    /* Charge le TSS. */
    __asm__ volatile ("ltr %w0" : : "r"(tss_selector) : "memory");
    return true;
}

bool gdt_is_user_mode(void) {
    uint64_t cs;
    __asm__ volatile ("mov %%cs, %0" : "=r"(cs));
    return (cs & 3u) == 3u;
}
