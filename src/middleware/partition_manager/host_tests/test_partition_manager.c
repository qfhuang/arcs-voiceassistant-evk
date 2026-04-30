#include "partition_manager.h"
#include "test_util.h"
#include "mock_storage.h"
#include <errno.h>

int g_test_failures = 0;
int g_test_count    = 0;

static void test_table_loaded(void)
{
    ASSERT_EQ_INT(g_partitions_count, 12);
    ASSERT_EQ_STR(g_partitions[0].name, "boot");
}

static void test_table_holds_64bit_size(void)
{
    const partition_desc_t *user_fs = partition_find_by_name("user_fs");
    ASSERT_NOT_NULL(user_fs);
    ASSERT_EQ_INT(user_fs->offset, 0x20000000ULL);
    ASSERT_EQ_INT(user_fs->size,   0x180000000ULL);
}

static void test_find_by_name_hit(void)
{
    const partition_desc_t *result = partition_find_by_name("cp_a");
    ASSERT_NOT_NULL(result);
    ASSERT_EQ_STR(result->name, "cp_a");
}

static void test_find_by_name_miss(void)
{
    const partition_desc_t *result = partition_find_by_name("no_such_partition");
    ASSERT_NULL(result);
}

static void test_find_by_name_null_arg(void)
{
    const partition_desc_t *result = partition_find_by_name(NULL);
    ASSERT_NULL(result);
}

static void test_find_by_name_empty_string(void)
{
    const partition_desc_t *result = partition_find_by_name("");
    ASSERT_NULL(result);
}

struct collect_ctx {
    const char *names[32];
    int         count;
};

static int collect_visitor(const partition_desc_t *p, void *ctx)
{
    struct collect_ctx *c = ctx;
    c->names[c->count++] = p->name;
    return 0;
}

static int stop_after_two_visitor(const partition_desc_t *p, void *ctx)
{
    struct collect_ctx *c = ctx;
    c->names[c->count++] = p->name;
    return c->count >= 2 ? 1 : 0;
}

static void test_foreach_visits_all_in_order(void)
{
    struct collect_ctx c = {0};
    partition_foreach(collect_visitor, &c);
    ASSERT_EQ_INT(c.count, 12);
    ASSERT_EQ_STR(c.names[0],  "boot");
    ASSERT_EQ_STR(c.names[5],  "ap_a");
    ASSERT_EQ_STR(c.names[10], "log_ring");
    ASSERT_EQ_STR(c.names[11], "user_fs");
}

static void test_foreach_stop_when_cb_returns_nonzero(void)
{
    struct collect_ctx c = {0};
    partition_foreach(stop_after_two_visitor, &c);
    ASSERT_EQ_INT(c.count, 2);
    ASSERT_EQ_STR(c.names[0], "boot");
    ASSERT_EQ_STR(c.names[1], "ota_data_0");
}

static void test_foreach_null_callback_is_noop(void)
{
    partition_foreach(NULL, NULL);
}

static void test_foreach_by_type_firmware_ap(void)
{
    struct collect_ctx c = {0};
    partition_foreach_by_type(PARTITION_TYPE_FIRMWARE, PARTITION_SUBTYPE_AP,
                              collect_visitor, &c);
    ASSERT_EQ_INT(c.count, 2);
    ASSERT_EQ_STR(c.names[0], "ap_a");
    ASSERT_EQ_STR(c.names[1], "ap_b");
}

static void test_foreach_by_type_metadata_ota_data(void)
{
    struct collect_ctx c = {0};
    partition_foreach_by_type(PARTITION_TYPE_METADATA, PARTITION_SUBTYPE_OTA_DATA,
                              collect_visitor, &c);
    ASSERT_EQ_INT(c.count, 2);
    ASSERT_EQ_STR(c.names[0], "ota_data_0");
    ASSERT_EQ_STR(c.names[1], "ota_data_1");
}

static void test_foreach_by_type_no_match_empty(void)
{
    struct collect_ctx c = {0};
    partition_foreach_by_type(PARTITION_TYPE_FACTORY, PARTITION_SUBTYPE_KEY,
                              collect_visitor, &c);
    ASSERT_EQ_INT(c.count, 0);
}

static void test_foreach_by_type_null_cb_is_noop(void)
{
    partition_foreach_by_type(PARTITION_TYPE_FIRMWARE, PARTITION_SUBTYPE_CP,
                              NULL, NULL);
}

static void test_read_happy_path(void)
{
    mock_storage_install(PARTITION_STORAGE_FLASH, 0x1000000);
    mock_storage_buf(PARTITION_STORAGE_FLASH)[0x050000 + 7] = 0xA5;

    const partition_desc_t *kv = partition_find_by_name("kv");
    uint8_t buf[16] = {0};
    int rc = partition_read(kv, 0, buf, sizeof(buf));
    ASSERT_EQ_INT(rc, 0);
    ASSERT_EQ_INT(buf[7], 0xA5);
    ASSERT_EQ_INT(buf[0], 0xFF);
    mock_storage_teardown();
}

static void test_read_rejects_oob(void)
{
    mock_storage_install(PARTITION_STORAGE_FLASH, 0x1000000);
    const partition_desc_t *kv = partition_find_by_name("kv");
    uint8_t buf[4];
    int rc = partition_read(kv, 0x10000 - 2, buf, 4);
    ASSERT_EQ_INT(rc, -EINVAL);
    mock_storage_teardown();
}

static void test_read_null_partition(void)
{
    uint8_t buf[4];
    ASSERT_EQ_INT(partition_read(NULL, 0, buf, 4), -EINVAL);
}

static void test_read_no_backend(void)
{
    mock_storage_teardown();
    const partition_desc_t *kv = partition_find_by_name("kv");
    uint8_t buf[4];
    ASSERT_EQ_INT(partition_read(kv, 0, buf, 4), -ENOENT);
}

static void test_bounds_check_survives_64bit_offset(void)
{
    /* user_fs: offset 0x20000000, size 0x180000000 (6 GiB). Verify the bounds
     * check on partition-relative offsets near 4 GiB is not silently truncated. */
    mock_storage_teardown();
    const partition_desc_t *user_fs = partition_find_by_name("user_fs");
    ASSERT_NOT_NULL(user_fs);
    uint8_t buf[4];
    ASSERT_EQ_INT(partition_read(user_fs, 0x17FFFFFFEULL, buf, 4), -EINVAL);
    ASSERT_EQ_INT(partition_read(user_fs, 0x100000000ULL, buf, 4), -ENOENT);
}

static void test_write_happy_path(void)
{
    mock_storage_install(PARTITION_STORAGE_FLASH, 0x1000000);
    const partition_desc_t *kv = partition_find_by_name("kv");
    uint8_t data[4] = { 0xDE, 0xAD, 0xBE, 0xEF };

    int rc = partition_write(kv, 0, data, sizeof(data));
    ASSERT_EQ_INT(rc, 0);
    ASSERT_EQ_INT(mock_storage_write_count(PARTITION_STORAGE_FLASH), 1);
    ASSERT_EQ_INT(mock_storage_buf(PARTITION_STORAGE_FLASH)[0x050000 + 0], 0xDE);
    ASSERT_EQ_INT(mock_storage_buf(PARTITION_STORAGE_FLASH)[0x050000 + 3], 0xEF);
    mock_storage_teardown();
}

static void test_write_blocks_ro_partition(void)
{
    mock_storage_install(PARTITION_STORAGE_FLASH, 0x1000000);
    const partition_desc_t *boot = partition_find_by_name("boot");
    uint8_t data[4] = {0};
    int rc = partition_write(boot, 0, data, sizeof(data));
    ASSERT_EQ_INT(rc, -EPERM);
    ASSERT_EQ_INT(mock_storage_write_count(PARTITION_STORAGE_FLASH), 0);
    mock_storage_teardown();
}

static void test_write_rejects_oob(void)
{
    mock_storage_install(PARTITION_STORAGE_FLASH, 0x1000000);
    const partition_desc_t *kv = partition_find_by_name("kv");
    uint8_t data[4] = {0};
    int rc = partition_write(kv, 0x10000 - 2, data, 4);
    ASSERT_EQ_INT(rc, -EINVAL);
    mock_storage_teardown();
}

static void test_write_null_args(void)
{
    uint8_t data[4];
    ASSERT_EQ_INT(partition_write(NULL, 0, data, 4), -EINVAL);
    const partition_desc_t *kv = partition_find_by_name("kv");
    ASSERT_EQ_INT(partition_write(kv, 0, NULL, 4), -EINVAL);
}

static void test_erase_happy_path(void)
{
    mock_storage_install(PARTITION_STORAGE_FLASH, 0x1000000);
    const partition_desc_t *kv = partition_find_by_name("kv");
    uint8_t dirty[4] = { 0, 0, 0, 0 };
    partition_write(kv, 0, dirty, 4);

    int rc = partition_erase(kv);
    ASSERT_EQ_INT(rc, 0);
    ASSERT_EQ_INT(mock_storage_erase_count(PARTITION_STORAGE_FLASH), 1);
    ASSERT_EQ_INT(mock_storage_buf(PARTITION_STORAGE_FLASH)[0x050000 + 0], 0xFF);
    ASSERT_EQ_INT(mock_storage_buf(PARTITION_STORAGE_FLASH)[0x050000 + 3], 0xFF);
    mock_storage_teardown();
}

static void test_erase_blocks_ro_partition(void)
{
    mock_storage_install(PARTITION_STORAGE_FLASH, 0x1000000);
    const partition_desc_t *boot = partition_find_by_name("boot");
    int rc = partition_erase(boot);
    ASSERT_EQ_INT(rc, -EROFS);
    ASSERT_EQ_INT(mock_storage_erase_count(PARTITION_STORAGE_FLASH), 0);
    mock_storage_teardown();
}

static void test_erase_null_partition(void)
{
    ASSERT_EQ_INT(partition_erase(NULL), -EINVAL);
}

static void test_erase_no_backend(void)
{
    mock_storage_teardown();
    const partition_desc_t *kv = partition_find_by_name("kv");
    ASSERT_EQ_INT(partition_erase(kv), -ENOENT);
}

int main(void)
{
    printf("partition_manager host tests\n");
    RUN_TEST(test_table_loaded);
    RUN_TEST(test_table_holds_64bit_size);
    RUN_TEST(test_find_by_name_hit);
    RUN_TEST(test_find_by_name_miss);
    RUN_TEST(test_find_by_name_null_arg);
    RUN_TEST(test_find_by_name_empty_string);
    RUN_TEST(test_foreach_visits_all_in_order);
    RUN_TEST(test_foreach_stop_when_cb_returns_nonzero);
    RUN_TEST(test_foreach_null_callback_is_noop);
    RUN_TEST(test_foreach_by_type_firmware_ap);
    RUN_TEST(test_foreach_by_type_metadata_ota_data);
    RUN_TEST(test_foreach_by_type_no_match_empty);
    RUN_TEST(test_foreach_by_type_null_cb_is_noop);
    RUN_TEST(test_read_happy_path);
    RUN_TEST(test_read_rejects_oob);
    RUN_TEST(test_read_null_partition);
    RUN_TEST(test_read_no_backend);
    RUN_TEST(test_bounds_check_survives_64bit_offset);
    RUN_TEST(test_write_happy_path);
    RUN_TEST(test_write_blocks_ro_partition);
    RUN_TEST(test_write_rejects_oob);
    RUN_TEST(test_write_null_args);
    RUN_TEST(test_erase_happy_path);
    RUN_TEST(test_erase_blocks_ro_partition);
    RUN_TEST(test_erase_null_partition);
    RUN_TEST(test_erase_no_backend);
    printf("\n%d tests, %d failures\n", g_test_count, g_test_failures);
    return g_test_failures == 0 ? 0 : 1;
}
