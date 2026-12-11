/* SPDX-License-Identifier: GPL-2.0-only */

#include "panic.h"
#include "serial.h"
#include "../arch/x86_64/exceptions.h"
#include "../arch/x86_64/isr.h"
#include "../arch/x86_64/pic.h"
#include "../arch/x86_64/pit.h"
#include "../arch/x86_64/keyboard.h"
#include "../kernel/task.h"
#include "../kernel/scheduler.h"
#include "../drivers/video.h"
#include "../mm/memory_map.h"
#include "../mm/memory_map_test.h"
#include "../mm/page_allocator.h"
#include "../mm/page_allocator_test.h"
#include "../mm/vmm.h"

#include <stdint.h>

#include "limine.h"

#define REQUEST __attribute__((used, section(".limine_requests"), aligned(8)))

__attribute__((used, section(".limine_requests_start"), aligned(8)))
static volatile uint64_t limine_requests_start[] = LIMINE_REQUESTS_START_MARKER;
REQUEST static volatile uint64_t limine_base_revision[3] = LIMINE_BASE_REVISION(3);
REQUEST static volatile struct limine_stack_size_request stack_size_request = {
    .id = LIMINE_STACK_SIZE_REQUEST_ID,
    .revision = 0,
    .stack_size = 64u * 1024u
};
REQUEST static volatile struct limine_memmap_request memory_map_request = {
    .id = LIMINE_MEMMAP_REQUEST_ID,
    .revision = 0
};
REQUEST static volatile struct limine_hhdm_request hhdm_request = {
    .id = LIMINE_HHDM_REQUEST_ID,
    .revision = 0
};
REQUEST static volatile struct limine_executable_address_request executable_address_request = {
    .id = LIMINE_EXECUTABLE_ADDRESS_REQUEST_ID,
    .revision = 0
};
REQUEST static volatile struct limine_paging_mode_request paging_mode_request = {
    .id = LIMINE_PAGING_MODE_REQUEST_ID,
    .revision = 0,
    .mode = LIMINE_PAGING_MODE_X86_64_4LVL,
    .max_mode = LIMINE_PAGING_MODE_X86_64_4LVL,
    .min_mode = LIMINE_PAGING_MODE_X86_64_4LVL
};

/* Requête framebuffer pour le graphisme (géré par ton pote). */
REQUEST static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID,
    .revision = 0
};
__attribute__((used, section(".limine_requests_end"), aligned(8)))
static volatile uint64_t limine_requests_end[] = LIMINE_REQUESTS_END_MARKER;

extern char __kernel_start[];
extern char __kernel_end[];

/* Compteur global pour la démo. */
static volatile uint64_t demo_counter = 0u;

/* --- Tâches de test pour l'ordonnanceur --- */

static void task_a_entry(void) {
    for (;;) {
        serial_write_line("[task A] vivant (tick)");
        for (volatile uint64_t delay = 0; delay < 1000000u; ++delay) {
            __asm__ volatile ("nop");
        }
        __asm__ volatile ("hlt");
    }
}

static void task_b_entry(void) {
    for (;;) {
        serial_write_line("[task B] actif (tick)");
        for (volatile uint64_t delay = 0; delay < 1500000u; ++delay) {
            __asm__ volatile ("nop");
        }
        __asm__ volatile ("hlt");
    }
}

__attribute__((noreturn)) void kernel_main(void) {
    if (!serial_init()) {
        kernel_panic("COM1 serial port did not become ready");
    }

    serial_write_line("[boot] OurOS x86-64 kernel starting");
    serial_log(SERIAL_LOG_INFO, "serial logger initialized");
    serial_write("[DEBUG] formatter self-check: ");
    serial_write_u64(42u);
    serial_write(" ");
    serial_write_hex64(42u);
    serial_write_line("");

    if (!exceptions_init()) {
        kernel_panic("could not install the x86-64 exception IDT");
    }
    serial_write_line("[boot] CPU exception IDT installed");

#if defined(OUR_OS_TEST_EXCEPTION)
    __asm__ volatile ("ud2");
#endif

    if (!LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision)) {
        kernel_panic("Limine does not support the requested protocol revision");
    }

    if (stack_size_request.response == 0) {
        kernel_panic("Limine did not acknowledge the requested kernel stack");
    }

    if (memory_map_request.response == 0 || hhdm_request.response == 0 ||
        executable_address_request.response == 0 || paging_mode_request.response == 0) {
        kernel_panic("Limine did not provide the memory map, HHDM, or kernel address");
    }
    if (paging_mode_request.response->mode != LIMINE_PAGING_MODE_X86_64_4LVL) {
        kernel_panic("Limine did not enable the requested four-level paging mode");
    }

    if (!memory_map_validation_self_test()) {
        kernel_panic("memory-map overflow, alignment, or overlap tests failed");
    }

    struct memory_map_summary memory_summary;
    if (!memory_map_init(memory_map_request.response, &memory_summary)) {
        kernel_panic("Limine physical memory map is invalid or unsupported");
    }

    const uint64_t kernel_virtual_start = (uint64_t)(uintptr_t)__kernel_start;
    const uint64_t kernel_virtual_end = (uint64_t)(uintptr_t)__kernel_end;
    const uint64_t executable_virtual_base = executable_address_request.response->virtual_base;
    const uint64_t executable_physical_base = executable_address_request.response->physical_base;
    if (kernel_virtual_start < executable_virtual_base ||
        kernel_virtual_end <= kernel_virtual_start ||
        kernel_virtual_end - executable_virtual_base > UINT64_MAX - executable_physical_base) {
        kernel_panic("Limine kernel physical address range is invalid");
    }
    const uint64_t kernel_physical_start = executable_physical_base +
        (kernel_virtual_start - executable_virtual_base);
    const uint64_t kernel_physical_end = executable_physical_base +
        (kernel_virtual_end - executable_virtual_base);
    const uint64_t kernel_physical_size = kernel_physical_end - kernel_physical_start;

    if (!page_allocator_init(hhdm_request.response->offset,
                             kernel_physical_start,
                             kernel_physical_size)) {
        kernel_panic("physical page allocator initialization failed");
    }

    if (!page_allocator_self_test()) {
        kernel_panic("physical page allocator self-test failed");
    }

    if (!vmm_prepare(hhdm_request.response->offset)) {
        kernel_panic("could not prepare an inactive clone of Limine page tables");
    }
    uint64_t stack_marker;
    if (!vmm_self_test(kernel_virtual_start, kernel_physical_start,
                       (uint64_t)(uintptr_t)memory_map_request.response,
                       (uint64_t)(uintptr_t)&stack_marker)) {
        kernel_panic("inactive four-level page table and permission self-test failed");
    }

    struct page_allocator_info allocator_info;
    if (!page_allocator_get_info(&allocator_info)) {
        kernel_panic("could not read physical page allocator statistics");
    }
    uint64_t inactive_root_physical, owned_table_pages;
    if (!vmm_get_inactive_root(&inactive_root_physical, &owned_table_pages)) {
        kernel_panic("inactive VMM root was not retained after self-test");
    }

    /* --- NOUVEAU : Interruptions matérielles --- */

    /* Remappe le PIC pour que les IRQ commencent à la vector 32. */
    pic_remap(32u, 40u);

    /* Installe les gestionnaires d'IRQ et d'appel système dans l'IDT. */
    if (!isr_install_irq_handlers()) {
        kernel_panic("could not install IRQ handlers");
    }
    serial_write_line("[boot] IRQ handlers installed (PIC remapped to 32-47)");

    if (!isr_install_syscall_handler()) {
        kernel_panic("could not install syscall handler");
    }
    serial_write_line("[boot] syscall handler installed (int 0x80)");

    /* Initialise le timer PIT à 100 Hz (10 ms par tick). */
    if (!pit_init(100u)) {
        kernel_panic("PIT timer initialization failed");
    }
    serial_write_line("[boot] PIT timer started at 100 Hz");

    /* Initialise le clavier PS/2. */
    if (!keyboard_init()) {
        serial_write_line("[warn] keyboard PS/2 initialization failed");
    } else {
        serial_write_line("[boot] PS/2 keyboard initialized (IRQ 1)");
    }

    /* --- Ordonnanceur et multitâche --- */
    if (!task_init()) {
        kernel_panic("task system initialization failed");
    }
    serial_write_line("[boot] task system initialized");

    if (!scheduler_init()) {
        kernel_panic("scheduler initialization failed");
    }
    serial_write_line("[boot] scheduler initialized");

    uint64_t task_a_id = task_create(task_a_entry);
    uint64_t task_b_id = task_create(task_b_entry);
    if (task_a_id == 0u || task_b_id == 0u) {
        kernel_panic("could not create test tasks");
    }
    serial_write("[boot] created task A id=");
    serial_write_u64(task_a_id);
    serial_write_line("");
    serial_write("[boot] created task B id=");
    serial_write_u64(task_b_id);
    serial_write_line("");

    /* --- Vérification framebuffer (graphisme) --- */
    if (framebuffer_request.response != 0 &&
        framebuffer_request.response->framebuffer_count > 0) {
        if (video_init(framebuffer_request.response)) {
            serial_write_line("[boot] framebuffer initialisé (graphisme actif)");
            video_clear(0x00222244);
            video_draw_title_bar("OurOS x86-64", 0xFFFFFF, 0x004488);
            video_draw_string(40, 60, "Bienvenue sur OurOS !", 0xFFFFFF, 0xFFFFFFFFu);
            video_draw_string(40, 80, "Multitâche + Graphisme", 0x00FF00, 0xFFFFFFFFu);
        } else {
            serial_write_line("[warn] framebuffer detection failed");
        }
    } else {
        serial_write_line("[info] aucun framebuffer Limine (mode texte uniquement)");
    }

    (void)limine_requests_start;
    (void)limine_requests_end;
    serial_write_line("[boot] Limine protocol and 64 KiB stack verified");
    serial_write_line("[boot] four-level x86-64 paging verified");
    serial_log(SERIAL_LOG_INFO, "Limine physical memory map validated");
    serial_log(SERIAL_LOG_INFO, "memory-map overflow, alignment, and overlap tests passed");
    serial_write("[mem] map entries: ");
    serial_write_u64(memory_summary.entry_count);
    serial_write_line("");
    serial_write("[mem] highest physical address: ");
    serial_write_hex64(memory_summary.max_physical_address);
    serial_write_line("");
    serial_write("[mem] highest usable physical address: ");
    serial_write_hex64(memory_summary.max_usable_physical_address);
    serial_write_line("");
    serial_write("[mem] usable bytes: ");
    serial_write_u64(memory_summary.usable_bytes);
    serial_write_line("");
    serial_write("[mem] fully usable pages: ");
    serial_write_u64(memory_summary.usable_full_pages);
    serial_write_line("");
    serial_write("[mem] allocator free pages: ");
    serial_write_u64(allocator_info.free_pages);
    serial_write_line("");
    serial_write("[mem] page bitmap at physical ");
    serial_write_hex64(allocator_info.bitmap_physical_address);
    serial_write(".. ");
    serial_write_hex64(allocator_info.bitmap_physical_address + allocator_info.bitmap_reserved_bytes);
    serial_write(", logical bytes=");
    serial_write_u64(allocator_info.bitmap_size_bytes);
    serial_write(", reserved bytes=");
    serial_write_u64(allocator_info.bitmap_reserved_bytes);
    serial_write_line("");
    serial_write("[mem] kernel physical range: ");
    serial_write_hex64(kernel_physical_start);
    serial_write("-");
    serial_write_hex64(kernel_physical_end);
    serial_write_line("");
    serial_write("[vmm] inactive owned PML4 at physical ");
    serial_write_hex64(inactive_root_physical);
    serial_write(", table pages=");
    serial_write_u64(owned_table_pages);
    serial_write_line("");
    serial_log(SERIAL_LOG_INFO, "bitmap verified disjoint from kernel and Limine-reserved regions");
    serial_log(SERIAL_LOG_INFO, "PMM allocation, contiguous-run, HHDM, reserved-page, and insufficient-memory checks passed");
    serial_log(SERIAL_LOG_INFO, "inactive VMM owned-root, CR3 switch readiness, mapping independence, translation, RW/US permissions, conditional NX, and cleanup tests passed");

    /* --- Boucle principale avec interruptions --- */
    serial_write_line("[boot] kernel initialization complete; entering main loop");

    /* Active les interruptions (les masques PIC sont déjà configurés). */
    __asm__ volatile ("sti");

    for (;;) {
        __asm__ volatile ("hlt");

        demo_counter++;

        /* Affiche le compteur de ticks et vérifie le clavier toutes les itérations. */
        if ((demo_counter % 100u) == 0u) {
            serial_write("[tick] ticks=");
            serial_write_u64(isr_get_ticks());
            serial_write(" counter=");
            serial_write_u64(demo_counter);
            serial_write_line("");
        }

        /* Traite les touches clavier disponibles. */
        while (keyboard_has_scancode()) {
            uint8_t scancode = keyboard_read_scancode();
            serial_write("[key] scancode=0x");
            serial_write_hex64(scancode);
            serial_write_line("");
        }
    }
}
