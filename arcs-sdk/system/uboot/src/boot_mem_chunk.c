#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "assert.h"

#include "boot_mem_chunk.h"
#include "stdio.h"
#include "sysheap.h"

#if defined(CONFIG_LISA_SDMMC_ACCESS_BUFFER_ALIGN_SIZE) && \
    (CONFIG_LISA_SDMMC_ACCESS_BUFFER_ALIGN_SIZE > 32)
#define BOOT_MEM_CHUNK_ALIGN CONFIG_LISA_SDMMC_ACCESS_BUFFER_ALIGN_SIZE
#else
#define BOOT_MEM_CHUNK_ALIGN 32U
#endif

struct boot_mem_chunk_item {
    uint8_t *buf;
    void *caller;
    uint32_t used: 1;
    uint32_t reserved: 31;
};

static struct boot_mem_chunk_item mem_chunk_items[MEM_CHUNK_COUNT];
static uint32_t boot_mem_chunk_initialized;

#define MEM_CHUNK_TRACE 0

static void boot_mem_large_chunk_reset_state(void)
{
    for (int i = 0; i < MEM_CHUNK_COUNT; i++) {
        mem_chunk_items[i].buf = NULL;
        mem_chunk_items[i].used = 0;
        mem_chunk_items[i].caller = NULL;
    }
}

int boot_mem_large_chunk_init(void)
{
    portENTER_CRITICAL();
    if (!boot_mem_chunk_initialized) {
        boot_mem_large_chunk_reset_state();
        boot_mem_chunk_initialized = 1;
    }
    portEXIT_CRITICAL();

    return 0;
}

void *boot_mem_large_chunk_get(uint32_t timeout_ms)
{
    uint8_t *ptr = NULL;
    uint32_t used_count = 0;

    (void)timeout_ms;
    boot_mem_large_chunk_init();

    portENTER_CRITICAL();
    for (int i = 0; i < MEM_CHUNK_COUNT; i++) {
        if (mem_chunk_items[i].used) {
            used_count++;
            continue;
        }

        if (mem_chunk_items[i].buf == NULL) {
            mem_chunk_items[i].buf = inram_malloc(BOOT_MEM_CHUNK_ALIGN, MEM_CHUNK_SIZE);
            if (mem_chunk_items[i].buf == NULL) {
                printf("boot adb: shell-buffer alloc failed chunk=%d size=%u used=%u/%u\n",
                       i, (unsigned)MEM_CHUNK_SIZE, (unsigned)used_count,
                       (unsigned)MEM_CHUNK_COUNT);
                break;
            }
        }

        mem_chunk_items[i].used = 1;
        mem_chunk_items[i].caller = __builtin_return_address(0);
        ptr = mem_chunk_items[i].buf;
        break;
    }

#if MEM_CHUNK_TRACE == 1
    if (ptr == NULL) {
        printf("boot mem large chunk get failed\n");
        for (int i = 0; i < MEM_CHUNK_COUNT; i++) {
            printf("chunk %d: %p, %p, %d\n", i, mem_chunk_items[i].buf, mem_chunk_items[i].caller,
                   mem_chunk_items[i].used);
        }
    } else {
        printf("boot mem large chunk get @ %p, caller: %p\r\n", ptr, __builtin_return_address(0));
    }
#endif

    if (ptr == NULL && used_count == MEM_CHUNK_COUNT) {
        printf("boot adb: shell-buffer busy used=%u/%u\n",
               (unsigned)used_count, (unsigned)MEM_CHUNK_COUNT);
    }

    portEXIT_CRITICAL();

    return ptr;
}

void boot_mem_large_chunk_put(void *ptr)
{
    portENTER_CRITICAL();

#if MEM_CHUNK_TRACE == 1
    printf("boot mem large chunk put @ %p, caller: %p\r\n", ptr, __builtin_return_address(0));
#endif

    for (int i = 0; i < MEM_CHUNK_COUNT; i++) {
        if (ptr == mem_chunk_items[i].buf) {
            mem_chunk_items[i].used = 0;
            mem_chunk_items[i].caller = 0;
            break;
        }
    }

    portEXIT_CRITICAL();
}

#ifdef BOOT_MEM_CHUNK_UNIT_TEST
void boot_mem_large_chunk_reset(void)
{
    portENTER_CRITICAL();
    boot_mem_large_chunk_reset_state();
    boot_mem_chunk_initialized = 0;
    portEXIT_CRITICAL();
}
#endif
