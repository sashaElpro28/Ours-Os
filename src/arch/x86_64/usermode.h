/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_ARCH_X86_64_USERMODE_H
#define OUR_OS_ARCH_X86_64_USERMODE_H

#include <stdint.h>

/* Passe en mode utilisateur (anneau 3).
   entry_point : adresse du code utilisateur à exécuter.
   user_stack  : pointeur de pile utilisateur (aligné 16 octets). */
void enter_user_mode(void *entry_point, uint64_t user_stack);

/* Sélecteurs de segment utilisateur. */
#define SEL_USER_CODE 0x1Bu   /* Code anneau 3. */
#define SEL_USER_DATA 0x23u   /* Données anneau 3. */

#endif
