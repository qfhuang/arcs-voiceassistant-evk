#ifndef __BOOT_OTA_REQUEST_H__
#define __BOOT_OTA_REQUEST_H__

#include <stdint.h>

#include "boot_partab.h"
#include "uboot_ota_api.h"

#define BOOT_OTA_REQUEST_MAGIC   0x5154414fU
#define BOOT_OTA_REQUEST_VERSION 1U

typedef struct {
    uint32_t magic;
    uint32_t version;
    uboot_ota_request_t request;
} boot_ota_request_record_t;

int boot_ota_request_is_valid(const uboot_ota_request_t *req);
int boot_ota_request_save(const uboot_ota_request_t *req);
int boot_ota_request_load(uboot_ota_request_t *req);
int boot_ota_request_clear(void);
boot_mode_t boot_ota_request_get_mode(void);
int boot_ota_request_set_mode(boot_mode_t mode);
int boot_ota_request_mark_update_mode(void);

#endif /* __BOOT_OTA_REQUEST_H__ */
