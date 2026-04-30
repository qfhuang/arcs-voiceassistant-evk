/**
 * @file storage_emmc.c
 * @brief Stub eMMC backend. Real implementation ships with the first
 *        app that needs eMMC partitions.
 */
#include <errno.h>
#include "storage_ops.h"

static int emmc_stub_read(uint64_t off, void *buf, size_t len)
{
    (void)off; (void)buf; (void)len;
    return -ENOSYS;
}

static int emmc_stub_write(uint64_t off, const void *data, size_t len)
{
    (void)off; (void)data; (void)len;
    return -ENOSYS;
}

static int emmc_stub_erase(uint64_t off, size_t len)
{
    (void)off; (void)len;
    return -ENOSYS;
}

static const struct storage_ops s_emmc_ops = {
    .read  = emmc_stub_read,
    .write = emmc_stub_write,
    .erase = emmc_stub_erase,
};

int storage_emmc_register(void)
{
    return storage_ops_register(PARTITION_STORAGE_EMMC, &s_emmc_ops);
}
