/*
 * Copyright (c) 2024, LISTENAI
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * USB MSC (Mass Storage Class) implementation using CherryUSB.
 *
 * Exposes the SD/SDMMC card as a USB mass storage device.
 *
 * CherryUSB MSC callback API (vs TinyUSB):
 *   usbd_msc_get_cap()     ← tud_msc_capacity_cb()
 *   usbd_msc_sector_read() ← tud_msc_read10_cb()
 *   usbd_msc_sector_write()← tud_msc_write10_cb()
 *
 * SCSI INQUIRY strings come from Kconfig:
 *   CONFIG_USBDEV_MSC_MANUFACTURER_STRING / PRODUCT_STRING / VERSION_STRING
 *
 * Eject detection: usbd_msc_get_popup() returns true when the host
 * issues a SCSI START STOP UNIT with load_eject=1, start=0.
 */

#define LOG_TAG "app-msc"
#define TAG     "app-msc"

#include "lisa_log.h"
#include "log_print.h"

#include "usbd_core.h"
#include "usbd_msc.h"

#include "disk/disk_access.h"
#include <disk/disk.h>

#include <stdint.h>
#include <string.h>

#ifndef LOGD
#define LOGD(fmt, ...) LISA_LOGD(TAG, fmt, ##__VA_ARGS__)
#endif
#ifndef LOGI
#define LOGI(fmt, ...) LISA_LOGI(TAG, fmt, ##__VA_ARGS__)
#endif
#ifndef LOGE
#define LOGE(fmt, ...) LISA_LOGE(TAG, fmt, ##__VA_ARGS__)
#endif

#define DISK_BLOCK_SIZE 512

/* ------------------------------------------------------------------ */
/* CherryUSB MSC callbacks                                             */
/* ------------------------------------------------------------------ */

/**
 * Report disk capacity to the host.
 * Called by CherryUSB in response to SCSI READ_CAPACITY_10.
 */
void usbd_msc_get_cap(uint8_t busid, uint8_t lun, uint32_t *block_num,
                      uint32_t *block_size)
{
    (void)busid; (void)lun;

    const char *pdrv = CONFIG_DISK_SDMMC_VOLUME_NAME;
    uint32_t sector_count = 0;
    uint32_t sector_size  = DISK_BLOCK_SIZE;

    if (disk_access_ioctl(pdrv, DISK_IOCTL_GET_SECTOR_COUNT, &sector_count) != 0 ||
        disk_access_ioctl(pdrv, DISK_IOCTL_GET_SECTOR_SIZE,  &sector_size)  != 0) {
        LOGE("Failed to read disk capacity, using defaults");
        sector_count = 0x1000; /* 4 MB fallback */
        sector_size  = DISK_BLOCK_SIZE;
    }

    *block_num  = sector_count;
    *block_size = sector_size;
    LOGD("cap: %lu blocks x %lu bytes", sector_count, sector_size);
}

/**
 * Read sectors from the SD card.
 * Returns 0 on success, negative on error.
 */
int usbd_msc_sector_read(uint8_t busid, uint8_t lun, uint32_t sector,
                         uint8_t *buffer, uint32_t length)
{
    (void)busid; (void)lun;

    const char *pdrv = CONFIG_DISK_SDMMC_VOLUME_NAME;

    if (disk_access_status(pdrv) != DISK_STATUS_OK) {
        LOGE("Disk not ready for read");
        return -1;
    }

    uint32_t num_blocks = length / DISK_BLOCK_SIZE;
    int ret = disk_access_read(pdrv, buffer, sector, num_blocks);
    if (ret != 0) {
        LOGE("disk_access_read failed: %d", ret);
        return -1;
    }
    return 0;
}

/**
 * Write sectors to the SD card.
 * Returns 0 on success, negative on error.
 */
int usbd_msc_sector_write(uint8_t busid, uint8_t lun, uint32_t sector,
                          uint8_t *buffer, uint32_t length)
{
    (void)busid; (void)lun;

    const char *pdrv = CONFIG_DISK_SDMMC_VOLUME_NAME;

    if (disk_access_status(pdrv) != DISK_STATUS_OK) {
        LOGE("Disk not ready for write");
        return -1;
    }

    uint32_t num_blocks = length / DISK_BLOCK_SIZE;
    int ret = disk_access_write(pdrv, buffer, sector, num_blocks);
    if (ret != 0) {
        LOGE("disk_access_write failed: %d", ret);
        return -1;
    }
    return 0;
}
