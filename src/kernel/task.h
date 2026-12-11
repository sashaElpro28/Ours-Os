/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef OUR_OS_KERNEL_TASK_H
#define OUR_OS_KERNEL_TASK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TASK_MAX 8u
#define TASK_STACK_SIZE (4u * 4096u)   /* 16 KiB par tâche */
#define TASK_STATE_RUNNING 0u
#define TASK_STATE_READY 1u
#define TASK_STATE_BLOCKED 2u
#define TASK_STATE_ZOMBIE 3u

typedef struct task {
    uint64_t id;
    uint8_t state;
    uint64_t rsp;               /* pointeur de pile sauvé */
    uint8_t stack[TASK_STACK_SIZE] __attribute__((aligned(16)));
    void (*entry)(void);        /* fonction d'entrée de la tâche */
} task_t;

/* Crée une nouvelle tâche. Retourne son ID ou 0 en cas d'échec. */
uint64_t task_create(void (*entry)(void));

/* Termine la tâche courante. */
void task_exit(void);

/* Retourne l'ID de la tâche courante. */
uint64_t task_current_id(void);

/* Retourne vrai si la tâche est dans l'état READY. */
bool task_is_ready(uint64_t id);

/* Change vers la tâche suivante (appelé par l'ordonnanceur). */
void task_switch(uint64_t next_id);

/* Initialise le système de tâches (appelé depuis kernel_main). */
bool task_init(void);

#endif
