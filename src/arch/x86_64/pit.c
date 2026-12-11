/* SPDX-License-Identifier: GPL-2.0-only */

#include "pit.h"
#include "pic.h"
#include "isr.h"
#include "../../kernel/scheduler.h"
#include "../x86_64/cpu.h"

#include <stdint.h>

#define PIT_CHANNEL0_DATA 0x40u
#define PIT_COMMAND       0x43u

/* Fréquence d'horloge du PIT : 1 193 182 Hz. */
#define PIT_BASE_FREQUENCY 1193182u

/* Mode 2 : générateur de taux, accès lobyte/hibyte, canal 0, binaire. */
#define PIT_MODE_CHANNEL0_RATE_GENERATOR 0x34u

static uint64_t pit_ticks = 0u;

static void pit_timer_handler(uint8_t irq) {
    (void)irq;
    ++pit_ticks;
    scheduler_tick();
}

bool pit_init(uint32_t frequency_hz) {
    if (frequency_hz == 0u || frequency_hz > PIT_BASE_FREQUENCY) {
        return false;
    }

    const uint16_t divisor = (uint16_t)(PIT_BASE_FREQUENCY / frequency_hz);
    if (divisor == 0u) {
        return false;
    }

    /* Enregistre le handler sur IRQ 0 (vecteur 32). */
    isr_register_irq(IRQ_BASE + IRQ_TIMER, pit_timer_handler);

    /* Configure le canal 0 en mode 2 (générateur de taux). */
    cpu_out8((uint16_t)PIT_COMMAND, PIT_MODE_CHANNEL0_RATE_GENERATOR);

    /* Écrit le diviseur : lobyte puis hibyte. */
    cpu_out8((uint16_t)PIT_CHANNEL0_DATA, (uint8_t)(divisor & 0xffu));
    cpu_out8((uint16_t)PIT_CHANNEL0_DATA, (uint8_t)((divisor >> 8) & 0xffu));

    /* Démarre les interruptions timer. */
    pic_unmask_irq(IRQ_TIMER);

    return true;
}

void pit_shutdown(void) {
    pic_mask_irq(IRQ_TIMER);
    cpu_out8((uint16_t)PIT_CHANNEL0_DATA, 0x00u);
    cpu_out8((uint16_t)PIT_CHANNEL0_DATA, 0x00u);
}

uint64_t pit_get_ticks(void) {
    return pit_ticks;
}
