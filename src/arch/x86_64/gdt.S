/* SPDX-License-Identifier: GPL-2.0-only */

.section .rodata, "a"
.align 8

/* Structure d'un descripteur de segment GDT (8 octets). */
.macro GDT_ENTRY base, limit, access, flags
    .word (\limit) & 0xffff                     /* Limite 0-15 */
    .word (\base) & 0xffff                      /* Base 0-15 */
    .byte ((\base) >> 16) & 0xff                /* Base 16-23 */
    .byte (\access)                             /* Accès */
    .byte (((\limit) >> 16) & 0x0f) | ((\flags) & 0xf0) /* Limite 16-19 + flags */
    .byte ((\base) >> 24) & 0xff                /* Base 24-31 */
.endm

.macro GDT_ENTRY64 base, limit, access, flags
    .word (\limit) & 0xffff
    .word (\base) & 0xffff
    .byte ((\base) >> 16) & 0xff
    .byte (\access)
    .byte (((\limit) >> 16) & 0x0f) | ((\flags) & 0xf0)
    .byte ((\base) >> 24) & 0xff
    .quad 0                                     /* Extension 64 bits (vide) */
.endm

/* Descripteurs de segment GDT. */
.global gdt_start
.type gdt_start, @object
gdt_start:
    GDT_ENTRY 0, 0, 0, 0                        /* Null descriptor */

    /* Code noyau (anneau 0) : exécutable, lisible, présent. */
    GDT_ENTRY64 0, 0xfffff, 0x9a, 0xa0

    /* Données noyau (anneau 0) : lisible, inscriptible, présent. */
    GDT_ENTRY64 0, 0xfffff, 0x92, 0xc0

    /* Code utilisateur (anneau 3) : exécutable, lisible, présent, DPL=3. */
    GDT_ENTRY64 0, 0xfffff, 0xfa, 0xa0

    /* Données utilisateur (anneau 3) : lisible, inscriptible, présent, DPL=3. */
    GDT_ENTRY64 0, 0xfffff, 0xf2, 0xc0

gdt_end:

/* Structure GDTR (limite + base). */
.global gdt_pointer
.type gdt_pointer, @object
gdt_pointer:
    .word gdt_end - gdt_start - 1
    .quad gdt_start

/* Table TSS (Task State Segment) pour la gestion des piles. */
.section .bss, "aw"
.align 8
.global tss
.type tss, @object
tss:
    .zero 168                                   /* TSS 64 bits (104 octets minimum) */

tss_end:

.section .rodata, "a"
.align 8
.global tss_pointer
.type tss_pointer, @object
tss_pointer:
    .word tss_end - tss - 1
    .quad tss

.size gdt_start, gdt_end - gdt_start
.size tss, tss_end - tss
