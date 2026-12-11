#include "panic.h"
#include "serial.h"
#include "../arch/x86_64/exceptions.h"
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
__attribute__((used, section(".limine_requests_end"), aligned(8)))
static volatile uint64_t limine_requests_end[] = LIMINE_REQUESTS_END_MARKER;

extern char __kernel_start[];
extern char __kernel_end[];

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

#ifdef OUR_OS_TEST_EXCEPTION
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
    serial_log(SERIAL_LOG_INFO, "inactive VMM owned-root, mapping independence, translation, RW/US permissions, conditional NX, and cleanup tests passed");
    serial_write_line("[boot] kernel initialization complete; idle loop entered");

    for (;;) {
        __asm__ volatile ("hlt");
    }
}
