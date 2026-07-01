/**
 * @file storage_flash.c
 * @brief partition_manager storage backend for the on-chip SPI flash,
 *        bridging to the arcs-sdk spiflash driver directly so we do not
 *        depend on the optional `listen_flash` wrapper middleware.
 */
#include <errno.h>
#include <stdint.h>
#include "arcs_ap_base.h"
#include "spiflash.h"
#include "storage_ops.h"

#if defined(CONFIG_LISA_FLASH_ARCS_ADDR_BYTES)
#define PM_FLASH_ADDR_BYTES CONFIG_LISA_FLASH_ARCS_ADDR_BYTES
#else
#define PM_FLASH_ADDR_BYTES 3
#endif

static FLASH_DEV s_pm_flash_dev = {
    .base_addr  = CMN_FLASHC_BASE,
    .d_width    = 4,
    .sclk_div   = 0xFF,
    .run_mod    = RUN_WITHOUT_INT,
    .timeout    = 2000000,
    .addr_bytes = PM_FLASH_ADDR_BYTES,
    .addr_auto  = 0,
};
static int s_pm_flash_ready = 0;

static int pm_flash_ensure_init(void)
{
    if (s_pm_flash_ready) return 0;
    int err = flash_init(&s_pm_flash_dev, 0, 0);
    if (err) return -EIO;
    s_pm_flash_ready = 1;
    return 0;
}

/* Flash devices are <= 4 GiB; an offset beyond UINT32_MAX is a caller bug and
 * MUST be rejected rather than silently truncated to off_t. */
static int flash_backend_read(uint64_t off, void *buf, size_t len)
{
    if (off > UINT32_MAX) return -EINVAL;
    int rc = pm_flash_ensure_init();
    if (rc) return rc;
    return flash_read(&s_pm_flash_dev, (off_t)off, buf, len) == 0 ? 0 : -EIO;
}

static int flash_backend_write(uint64_t off, const void *data, size_t len)
{
    if (off > UINT32_MAX) return -EINVAL;
    int rc = pm_flash_ensure_init();
    if (rc) return rc;
    return flash_write(&s_pm_flash_dev, (off_t)off, data, len) == 0 ? 0 : -EIO;
}

static int flash_backend_erase(uint64_t off, size_t len)
{
    if (off > UINT32_MAX) return -EINVAL;
    int rc = pm_flash_ensure_init();
    if (rc) return rc;
    return flash_erase(&s_pm_flash_dev, (off_t)off, len) == 0 ? 0 : -EIO;
}

static const struct storage_ops s_flash_ops = {
    .read  = flash_backend_read,
    .write = flash_backend_write,
    .erase = flash_backend_erase,
};

int storage_flash_register(void)
{
    return storage_ops_register(PARTITION_STORAGE_FLASH, &s_flash_ops);
}
