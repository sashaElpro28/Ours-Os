/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_KERNEL_SCHEDULER_H
#define OUR_OS_KERNEL_SCHEDULER_H

#include <stdbool.h>
#include <stdint.h>

#include "task.h"

/* Appelé à chaque tick du timer PIT pour changer de tâche. */
void scheduler_tick(void);

/* Initialise l'ordonnanceur. */
bool scheduler_init(void);

/* Retourne vrai si l'ordonnanceur est actif. */
bool scheduler_is_running(void);

#endif
