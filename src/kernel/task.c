/* SPDX-License-Identifier: GPL-2.0-only */

#include "task.h"
#include "panic.h"
#include "../mm/page_allocator.h"

#include <stdint.h>

static task_t tasks[TASK_MAX];
static uint64_t current_task_id = 0u;
static uint64_t next_task_id = 1u;
static bool task_system_initialized = false;

/* Déclarations externes pour l'assembleur. */
extern void context_switch(void *old, void *new);

static uint64_t allocate_task_id(void) {
    return next_task_id++;
}

static void task_entry_wrapper(void) {
    /* Appelle le point d'entrée de la tâche courante. */
    if (current_task_id < TASK_MAX && tasks[current_task_id].entry != 0) {
        tasks[current_task_id].entry();
    }
    task_exit();
}

bool task_init(void) {
    for (uint64_t i = 0u; i < TASK_MAX; ++i) {
        tasks[i].id = 0u;
        tasks[i].state = TASK_STATE_ZOMBIE;
        tasks[i].rsp = 0u;
        tasks[i].entry = 0;
        for (uint64_t j = 0u; j < TASK_STACK_SIZE; ++j) {
            tasks[i].stack[j] = 0u;
        }
    }
    current_task_id = 0u;
    next_task_id = 1u;
    task_system_initialized = true;

    /* La tâche 0 est le noyau lui-même (tâche idle). */
    tasks[0].id = 0u;
    tasks[0].state = TASK_STATE_RUNNING;
    tasks[0].entry = 0;
    return true;
}

uint64_t task_create(void (*entry)(void)) {
    if (!task_system_initialized || entry == 0) {
        return 0u;
    }

    /* Trouve un slot libre. */
    uint64_t slot = 0u;
    bool found = false;
    for (uint64_t i = 1u; i < TASK_MAX; ++i) {
        if (tasks[i].state == TASK_STATE_ZOMBIE || tasks[i].id == 0u) {
            slot = i;
            found = true;
            break;
        }
    }
    if (!found) {
        return 0u;
    }

    task_t *task = &tasks[slot];
    task->id = allocate_task_id();
    task->state = TASK_STATE_READY;
    task->entry = entry;
    task->rsp = 0u;

    /* Initialise la pile pour que context_switch puisse y restaurer les
       registres et sauter vers task_entry_wrapper. */
    uint64_t *sp = (uint64_t *)(task->stack + TASK_STACK_SIZE);
    sp -= 7u;  /* r15, r14, r13, r12, rbx, rbp, rip */

    sp[0] = 0u;  /* r15 */
    sp[1] = 0u;  /* r14 */
    sp[2] = 0u;  /* r13 */
    sp[3] = 0u;  /* r12 */
    sp[4] = 0u;  /* rbx */
    sp[5] = 0u;  /* rbp */
    sp[6] = (uint64_t)task_entry_wrapper;  /* rip */

    task->rsp = (uint64_t)sp;
    return task->id;
}

void task_exit(void) {
    if (!task_system_initialized || current_task_id == 0u) {
        /* Le noyau ne peut pas s'arrêter. */
        for (;;) {
            __asm__ volatile ("hlt");
        }
    }

    tasks[current_task_id].state = TASK_STATE_ZOMBIE;
    tasks[current_task_id].entry = 0;

    /* Passe à la prochaine tâche (ordonnanceur sera appelé par le timer). */
    __asm__ volatile ("hlt");
    for (;;) {
        __asm__ volatile ("hlt");
    }
}

uint64_t task_current_id(void) {
    return current_task_id;
}

/* Appelé par l'ordonnanceur pour effectuer le changement de tâche. */
void task_switch(uint64_t next_id) {
    if (!task_system_initialized || next_id >= TASK_MAX ||
        tasks[next_id].state != TASK_STATE_READY) {
        return;
    }

    task_t *old_task = &tasks[current_task_id];
    task_t *new_task = &tasks[next_id];

    if (old_task->state == TASK_STATE_RUNNING) {
        old_task->state = TASK_STATE_READY;
    }
    new_task->state = TASK_STATE_RUNNING;
    current_task_id = next_id;

    context_switch(old_task, new_task);
}

/* Retourne le pointeur de la tâche courante (pour l'ordonnanceur). */
task_t *task_get_current(void) {
    if (current_task_id < TASK_MAX) {
        return &tasks[current_task_id];
    }
    return 0;
}

bool task_is_ready(uint64_t id) {
    if (id >= TASK_MAX) {
        return false;
    }
    return tasks[id].state == TASK_STATE_READY;
}
