/**
 * @file storage_backends.h
 * @brief Internal header: device-side backend registration entry points.
 */
#ifndef __PARTITION_STORAGE_BACKENDS_H__
#define __PARTITION_STORAGE_BACKENDS_H__

#ifdef __cplusplus
extern "C" {
#endif

#ifdef CONFIG_PARTITION_MANAGER_FLASH
int storage_flash_register(void);
#endif

#ifdef CONFIG_PARTITION_MANAGER_EMMC
int storage_emmc_register(void);
#endif

#ifdef __cplusplus
}
#endif

#endif /* __PARTITION_STORAGE_BACKENDS_H__ */
