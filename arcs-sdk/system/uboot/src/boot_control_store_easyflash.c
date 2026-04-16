#include "boot_control_store.h"

#include <stdbool.h>
#include <string.h>

#include "boot_env.h"
#include "easyflash.h"

#define BOOT_OTA_REQUEST_EF_KEY      "boot.ota.request"

static int boot_control_store_prepare(void)
{
    static bool inited;

    if (!inited) {
        if (easyflash_init() != EF_NO_ERR) {
            return -1;
        }
        inited = true;
    }

    return 0;
}

int boot_control_store_save(const boot_ota_request_record_t *record)
{
    if (record == NULL) {
        return -1;
    }

    if (boot_control_store_prepare() != 0) {
        return -1;
    }

    return ef_set_env_blob(BOOT_OTA_REQUEST_EF_KEY, record, sizeof(*record)) == EF_NO_ERR ? 0 : -1;
}

int boot_control_store_load(boot_ota_request_record_t *record)
{
    size_t len;

    if (record == NULL) {
        return -1;
    }

    if (boot_control_store_prepare() != 0) {
        return -1;
    }

    len = ef_get_env_blob(BOOT_OTA_REQUEST_EF_KEY, record, sizeof(*record), NULL);
    return len == sizeof(*record) ? 0 : -1;
}

int boot_control_store_clear(void)
{
    if (boot_control_store_prepare() != 0) {
        return -1;
    }

    return ef_del_env(BOOT_OTA_REQUEST_EF_KEY) == EF_NO_ERR ? 0 : -1;
}

int boot_control_store_get_mode(boot_mode_t *mode)
{
    char *value;

    if (mode == NULL) {
        return -1;
    }

    if (boot_control_store_prepare() != 0) {
        return -1;
    }

    value = ef_get_env(BOOT_ENV_KEY_MODE);
    if (value == NULL || strcmp(value, BOOT_MODE_VAL_NORMAL) == 0) {
        *mode = BOOT_MODE_NORMAL;
        return 0;
    }

    if (strcmp(value, BOOT_MODE_VAL_UPDATE) == 0) {
        *mode = BOOT_MODE_UPDATE;
        return 0;
    }

    return -1;
}

int boot_control_store_set_mode(boot_mode_t mode)
{
    const char *value;

    if (boot_control_store_prepare() != 0) {
        return -1;
    }

    switch (mode) {
    case BOOT_MODE_UPDATE:
    case BOOT_MODE_UPDATE:
        value = BOOT_MODE_VAL_UPDATE;
        break;
    case BOOT_MODE_NORMAL:
    default:
        value = BOOT_MODE_VAL_NORMAL;
        break;
    }

    return ef_set_and_save_env(BOOT_ENV_KEY_MODE, value) == EF_NO_ERR ? 0 : -1;
}
