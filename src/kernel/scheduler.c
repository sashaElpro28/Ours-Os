/* SPDX-License-Identifier: GPL-2.0-only */

#include "scheduler.h"
#include "task.h"

#include <stdbool.h>
#include <stdint.h>

static bool scheduler_active = false;
static uint64_t scheduler_ticks = 0u;

bool scheduler_init(void) {
    scheduler_active = true;
    scheduler_ticks = 0u;
    return true;
}

void scheduler_tick(void) {
    if (!scheduler_active) {
        return;
    }

    ++scheduler_ticks;

    /* Cherche la prochaine tâche READY en round-robin. */
    uint64_t current = task_current_id();
    uint64_t next = current;

    for (uint64_t i = 1u; i <= TASK_MAX; ++i) {
        uint64_t candidate = (current + i) % TASK_MAX;
        if (candidate == 0u) {
            continue;  /* Ne saute pas sur la tâche idle du noyau sauf si c'est la seule. */
        }
        if (task_is_ready(candidate)) {
            next = candidate;
            break;
        }
    }

    /* Si aucune autre tâche n'est prête, reste sur la courante (ou idle). */
    if (next == current) {
        return;
    }

    task_switch(next);
}

bool scheduler_is_running(void) {
    return scheduler_active;
}

uint64_t scheduler_get_ticks(void) {
    return scheduler_ticks;
}
