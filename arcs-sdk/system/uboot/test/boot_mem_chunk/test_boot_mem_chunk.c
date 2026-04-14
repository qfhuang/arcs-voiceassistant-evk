#include "unity.h"

#ifdef RUN_TEST
#undef RUN_TEST
#endif
#define RUN_TEST(TestFunc, TestLineNum) UnityDefaultTestRun(TestFunc, #TestFunc, TestLineNum)

#ifdef TEST_ASSERT_EQUAL_INT
#undef TEST_ASSERT_EQUAL_INT
#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "boot_mem_chunk.h"

#define TEST_ASSERT_EQUAL_INT(expected, actual) TEST_ASSERT_EQUAL_UINT32((uint32_t)(expected), (uint32_t)(actual))

static uint8_t g_chunks[MEM_CHUNK_COUNT][MEM_CHUNK_SIZE];
static size_t g_alloc_calls;
static void *g_last_freed;
static size_t g_last_align;

void *inram_malloc(size_t align, size_t size)
{
    g_last_align = align;
    (void)align;
    if (size != MEM_CHUNK_SIZE || g_alloc_calls >= MEM_CHUNK_COUNT) {
        return NULL;
    }

    return g_chunks[g_alloc_calls++];
}

void inram_free(void *ptr)
{
    g_last_freed = ptr;
}

void setUp(void)
{
    boot_mem_large_chunk_reset();
    memset(g_chunks, 0, sizeof(g_chunks));
    g_alloc_calls = 0;
    g_last_freed = NULL;
    g_last_align = 0;
}

void tearDown(void)
{
}

void test_init_keeps_shell_chunks_lazy_until_first_use(void)
{
    TEST_ASSERT_EQUAL_INT(0, boot_mem_large_chunk_init());
    TEST_ASSERT_EQUAL_UINT32(0u, g_alloc_calls);
}

void test_get_allocates_one_chunk_on_first_use(void)
{
    void *ptr;

    TEST_ASSERT_EQUAL_INT(0, boot_mem_large_chunk_init());

    ptr = boot_mem_large_chunk_get(0);

    TEST_ASSERT_TRUE(ptr == g_chunks[0]);
    TEST_ASSERT_EQUAL_UINT32(1u, g_alloc_calls);
}

void test_get_uses_sdmmc_dma_alignment_for_large_chunk(void)
{
    void *ptr;

    TEST_ASSERT_EQUAL_INT(0, boot_mem_large_chunk_init());

    ptr = boot_mem_large_chunk_get(0);

    TEST_ASSERT_TRUE(ptr == g_chunks[0]);
    TEST_ASSERT_EQUAL_UINT32(CONFIG_LISA_SDMMC_ACCESS_BUFFER_ALIGN_SIZE, g_last_align);
}

void test_put_reuses_chunk_without_reallocating_pool(void)
{
    void *first;
    void *second;

    TEST_ASSERT_EQUAL_INT(0, boot_mem_large_chunk_init());

    first = boot_mem_large_chunk_get(0);
    boot_mem_large_chunk_put(first);
    second = boot_mem_large_chunk_get(0);

    TEST_ASSERT_TRUE(first == second);
    TEST_ASSERT_EQUAL_UINT32(1u, g_alloc_calls);
    TEST_ASSERT_TRUE(g_last_freed == NULL);
}

int main(void)
{
    UnityBegin("system/uboot/test/boot_mem_chunk/test_boot_mem_chunk.c");

    RUN_TEST(test_init_keeps_shell_chunks_lazy_until_first_use, __LINE__);
    RUN_TEST(test_get_allocates_one_chunk_on_first_use, __LINE__);
    RUN_TEST(test_get_uses_sdmmc_dma_alignment_for_large_chunk, __LINE__);
    RUN_TEST(test_put_reuses_chunk_without_reallocating_pool, __LINE__);

    return UnityEnd();
}
