#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <easyflash.h>
#include <FreeRTOS.h>
#include <semphr.h>

#include "boot_flash.h"

static const ef_env default_env_set[] = {
    {"ef_test", "1"},
};

static SemaphoreHandle_t flash_lock;

EfErrCode ef_port_init(ef_env const **default_env, size_t *default_env_size)
{
    *default_env = default_env_set;
    *default_env_size = sizeof(default_env_set) / sizeof(default_env_set[0]);

    if (boot_flash_init() != 0) {
        return EF_READ_ERR;
    }

    if (flash_lock == NULL) {
        flash_lock = xSemaphoreCreateMutex();
        if (flash_lock == NULL) {
            return EF_ENV_FULL;
        }
    }

    return EF_NO_ERR;
}

EfErrCode ef_port_read(uint32_t addr, uint32_t *buf, size_t size)
{
    if (buf == NULL || addr < 0x30000000U) {
        return EF_READ_ERR;
    }

    boot_flash_read((uint8_t *)addr, (uint8_t *)buf, size);
    return EF_NO_ERR;
}

EfErrCode ef_port_erase(uint32_t addr, size_t size)
{
    if (addr < 0x30000000U) {
        return EF_ERASE_ERR;
    }

    return boot_flash_erase((uint8_t *)addr, size) == 0 ? EF_NO_ERR : EF_ERASE_ERR;
}

EfErrCode ef_port_write(uint32_t addr, const uint32_t *buf, size_t size)
{
    if (buf == NULL || addr < 0x30000000U) {
        return EF_WRITE_ERR;
    }

    return boot_flash_write((uint8_t *)addr, (uint8_t *)buf, size) == 0 ? EF_NO_ERR : EF_WRITE_ERR;
}

void ef_port_env_lock(void)
{
    if (flash_lock != NULL) {
        xSemaphoreTake(flash_lock, portMAX_DELAY);
    }
}

void ef_port_env_unlock(void)
{
    if (flash_lock != NULL) {
        xSemaphoreGive(flash_lock);
    }
}

void ef_log_debug(const char *file, const long line, const char *format, ...)
{
    (void)file;
    (void)line;
    (void)format;
}

void ef_log_info(const char *format, ...)
{
    va_list args;

    va_start(args, format);
    vprintk(format, args);
    va_end(args);
}

void ef_print(const char *format, ...)
{
    va_list args;

    va_start(args, format);
    vprintk(format, args);
    va_end(args);
}
