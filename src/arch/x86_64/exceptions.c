/* SPDX-License-Identifier: GPL-2.0-only */

#include "exceptions.h"

#include "../../kernel/panic.h"

#include <stdint.h>

#define IDT_ENTRIES 256u
#define IDT_PRESENT_INTERRUPT_GATE 0x8eu

struct idt_gate {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t type_attributes;
    uint16_t offset_middle;
    uint32_t offset_high;
    uint32_t reserved;
} __attribute__((packed));

struct idt_register {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

static struct idt_gate idt[IDT_ENTRIES] __attribute__((aligned(16)));
extern void (*exception_stub_table[32u])(void);

/* Installe une porte d'interruption pour un vecteur donné. */
void idt_set_gate(uint32_t vector, void *handler) {
    if (vector >= IDT_ENTRIES || handler == 0) {
        return;
    }

    const uint64_t address = (uint64_t)handler;
    uint16_t code_selector;
    __asm__ volatile ("mov %%cs, %0" : "=r"(code_selector));

    idt[vector] = (struct idt_gate) {
        .offset_low = (uint16_t)(address & 0xffffu),
        .selector = code_selector,
        .ist = 0,
        .type_attributes = IDT_PRESENT_INTERRUPT_GATE,
        .offset_middle = (uint16_t)((address >> 16) & 0xffffu),
        .offset_high = (uint32_t)(address >> 32),
        .reserved = 0
    };
}

bool exceptions_init(void) {
    uint16_t code_selector;
    __asm__ volatile ("mov %%cs, %0" : "=r"(code_selector));
    if ((code_selector & 3u) != 0u || code_selector == 0u) {
        return false;
    }

    for (uint64_t vector = 0; vector < 32u; ++vector) {
        const uint64_t address = (uint64_t)exception_stub_table[vector];
        idt[vector] = (struct idt_gate) {
            .offset_low = (uint16_t)(address & 0xffffu),
            .selector = code_selector,
            .ist = 0,
            .type_attributes = IDT_PRESENT_INTERRUPT_GATE,
            .offset_middle = (uint16_t)((address >> 16) & 0xffffu),
            .offset_high = (uint32_t)(address >> 32),
            .reserved = 0
        };
    }

    /* Les entrées 32-255 restent à zéro jusqu'à ce qu'un handler les installe
       via idt_set_gate(). L'IDT est rechargée après chaque ajout. */

    const struct idt_register idtr = {
        .limit = (uint16_t)(sizeof(idt) - 1u),
        .base = (uint64_t)idt
    };
    __asm__ volatile ("lidt %0" : : "m"(idtr) : "memory");
    return true;
}

/* Recharge l'IDT après l'ajout de nouvelles portes. */
void idt_reload(void) {
    const struct idt_register idtr = {
        .limit = (uint16_t)(sizeof(idt) - 1u),
        .base = (uint64_t)idt
    };
    __asm__ volatile ("lidt %0" : : "m"(idtr) : "memory");
}
