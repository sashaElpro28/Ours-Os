/* SPDX-License-Identifier: GPL-2.0-only */

#include "mouse.h"
#include "pic.h"
#include "isr.h"
#include "../x86_64/cpu.h"

#include <stdint.h>

#define PS2_DATA_PORT 0x60u
#define PS2_STATUS_PORT 0x64u

#define MOUSE_BUFFER_SIZE 16u

static volatile struct mouse_event mouse_buffer[MOUSE_BUFFER_SIZE];
static volatile uint32_t mouse_head = 0u;
static volatile uint32_t mouse_tail = 0u;

int32_t cursor_x = 320u;
int32_t cursor_y = 240u;

/* Décodage du protocole PS/2 souris (3 octets par paquet). */
static uint8_t mouse_packet[3];
static uint8_t mouse_packet_index = 0u;
static bool mouse_sync = false;

static void mouse_handler(uint8_t irq) {
    (void)irq;

    uint8_t data = cpu_in8((uint16_t)PS2_DATA_PORT);

    /* Décodage du paquet de 3 octets PS/2. */
    if (!mouse_sync) {
        /* Attend le premier octet (bit 3 = 1 pour synchronisation). */
        if ((data & 0x08u) != 0u) {
            mouse_packet[0] = data;
            mouse_packet_index = 1u;
            mouse_sync = true;
        }
        pic_eoi(1u);
        return;
    }

    mouse_packet[mouse_packet_index++] = data;

    if (mouse_packet_index >= 3u) {
        /* Paquet complet. */
        struct mouse_event ev;
        ev.dx = (int8_t)mouse_packet[1];
        ev.dy = -(int8_t)mouse_packet[2];  /* Y inversé (écran vers le bas). */
        ev.dz = 0;
        ev.buttons = mouse_packet[0] & 0x07u;

        uint32_t next_head = (mouse_head + 1u) % MOUSE_BUFFER_SIZE;
        if (next_head != mouse_tail) {
            mouse_buffer[mouse_head] = ev;
            mouse_head = next_head;
        }

        mouse_sync = false;
        mouse_packet_index = 0u;
    }

    pic_eoi(1u);
}

bool mouse_init(void) {
    /* Active la souris PS/2. */
    cpu_out8((uint16_t)PS2_STATUS_PORT, 0xA8u);  /* Activer le deuxième port PS/2. */
    cpu_out8((uint16_t)PS2_STATUS_PORT, 0xD4u);  /* Écrire à la souris. */
    cpu_out8((uint16_t)PS2_DATA_PORT, 0xF4u);    /* Activer l'envoi de données. */

    /* Ignore l'ACK de la souris. */
    for (volatile uint32_t i = 0; i < 10000u; ++i) {
        if ((cpu_in8((uint16_t)PS2_STATUS_PORT) & 0x01u) != 0u) {
            cpu_in8((uint16_t)PS2_DATA_PORT);
            break;
        }
    }

    isr_register_irq(IRQ_BASE + IRQ_MOUSE, mouse_handler);
    pic_unmask_irq(IRQ_MOUSE);
    return true;
}

bool mouse_read(struct mouse_event *event) {
    if (mouse_head == mouse_tail || event == 0) {
        return false;
    }

    *event = mouse_buffer[mouse_tail];
    mouse_tail = (mouse_tail + 1u) % MOUSE_BUFFER_SIZE;
    return true;
}

bool mouse_has_event(void) {
    return mouse_head != mouse_tail;
}
