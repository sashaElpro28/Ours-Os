/* SPDX-License-Identifier: GPL-2.0-only */

#include "keyboard.h"
#include "pic.h"
#include "isr.h"
#include "../kernel/serial.h"
#include "../x86_64/cpu.h"

#include <stdint.h>

#define KEYBOARD_DATA_PORT 0x60u
#define KEYBOARD_STATUS_PORT 0x64u

#define KEYBOARD_BUFFER_SIZE 16u

static volatile uint8_t keyboard_buffer[KEYBOARD_BUFFER_SIZE];
static volatile uint32_t keyboard_head = 0u;
static volatile uint32_t keyboard_tail = 0u;

static void keyboard_handler(uint8_t irq) {
    (void)irq;

    uint8_t scancode = cpu_in8((uint16_t)KEYBOARD_DATA_PORT);

    uint32_t next_head = (keyboard_head + 1u) % KEYBOARD_BUFFER_SIZE;
    if (next_head != keyboard_tail) {
        keyboard_buffer[keyboard_head] = scancode;
        keyboard_head = next_head;
    }

    pic_eoi(IRQ_KEYBOARD);
}

bool keyboard_init(void) {
    isr_register_irq(IRQ_BASE + IRQ_KEYBOARD, keyboard_handler);
    pic_unmask_irq(IRQ_KEYBOARD);
    return true;
}

uint8_t keyboard_read_scancode(void) {
    if (keyboard_head == keyboard_tail) {
        return 0u;
    }

    uint8_t scancode = keyboard_buffer[keyboard_tail];
    keyboard_tail = (keyboard_tail + 1u) % KEYBOARD_BUFFER_SIZE;
    return scancode;
}

bool keyboard_has_scancode(void) {
    return keyboard_head != keyboard_tail;
}
