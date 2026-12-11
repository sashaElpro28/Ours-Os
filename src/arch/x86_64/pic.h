/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_ARCH_X86_64_PIC_H
#define OUR_OS_ARCH_X86_64_PIC_H

#include <stdint.h>

/* Remappe le PIC 8259 pour que les IRQ commencent à l'interruption 32,
   évitant ainsi les conflits avec les exceptions CPU (0-31). */
void pic_remap(uint8_t offset_master, uint8_t offset_slave);

/* Envoie un EOI (End Of Interrupt) au PIC concerné. */
void pic_eoi(uint8_t irq);

/* Masque/démasque une IRQ spécifique. */
void pic_mask_irq(uint8_t irq);
void pic_unmask_irq(uint8_t irq);

#endif
