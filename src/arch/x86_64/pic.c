/* SPDX-License-Identifier: GPL-2.0-only */

#include "pic.h"

#include "../x86_64/cpu.h"

#define PIC1_COMMAND 0x20u
#define PIC1_DATA    0x21u
#define PIC2_COMMAND 0xA0u
#define PIC2_DATA    0xA1u

#define ICW1_INIT       0x10u
#define ICW1_ICW4       0x01u
#define ICW4_8086       0x01u

static void io_wait(void) {
    /* Petite attente pour que le PIC traite la commande. */
    cpu_out8(0x80u, 0x00u);
}

void pic_remap(uint8_t offset_master, uint8_t offset_slave) {
    uint8_t master_mask = cpu_in8((uint16_t)PIC1_DATA);
    uint8_t slave_mask  = cpu_in8((uint16_t)PIC2_DATA);

    /* Démarrage de la séquence d'initialisation. */
    cpu_out8((uint16_t)PIC1_COMMAND, ICW1_INIT | ICW1_ICW4);
    io_wait();
    cpu_out8((uint16_t)PIC2_COMMAND, ICW1_INIT | ICW1_ICW4);
    io_wait();

    /* Offsets des interruptions. */
    cpu_out8((uint16_t)PIC1_DATA, offset_master);
    io_wait();
    cpu_out8((uint16_t)PIC2_DATA, offset_slave);
    io_wait();

    /* Configuration en cascade (IRQ2 -> PIC esclave). */
    cpu_out8((uint16_t)PIC1_DATA, 0x04u);
    io_wait();
    cpu_out8((uint16_t)PIC2_DATA, 0x02u);
    io_wait();

    /* Mode 8086. */
    cpu_out8((uint16_t)PIC1_DATA, ICW4_8086);
    io_wait();
    cpu_out8((uint16_t)PIC2_DATA, ICW4_8086);
    io_wait();

    /* Restaure les masques. */
    cpu_out8((uint16_t)PIC1_DATA, master_mask);
    cpu_out8((uint16_t)PIC2_DATA, slave_mask);
}

void pic_eoi(uint8_t irq) {
    if (irq >= 8u) {
        cpu_out8((uint16_t)PIC2_COMMAND, 0x20u);
    }
    cpu_out8((uint16_t)PIC1_COMMAND, 0x20u);
}

void pic_mask_irq(uint8_t irq) {
    uint16_t port;
    uint8_t value;

    if (irq < 8u) {
        port = PIC1_DATA;
    } else {
        port = PIC2_DATA;
        irq -= 8u;
    }

    value = cpu_in8(port) | (uint8_t)(1u << irq);
    cpu_out8(port, value);
}

void pic_unmask_irq(uint8_t irq) {
    uint16_t port;
    uint8_t value;

    if (irq < 8u) {
        port = PIC1_DATA;
    } else {
        port = PIC2_DATA;
        irq -= 8u;
    }

    value = cpu_in8(port) & (uint8_t)~(1u << irq);
    cpu_out8(port, value);
}
