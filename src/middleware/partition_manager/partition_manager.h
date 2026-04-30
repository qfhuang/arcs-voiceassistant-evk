/**
 * @file partition_manager.h
 * @brief Runtime partition manager API — consumes partitions_gen.h produced by
 *        script/partition_gen.
 * @copyright Copyright (C) 2026 ANHUI LISTENAI Co., Ltd. All Rights Reserved.
 */
#ifndef __PARTITION_MANAGER_H__
#define __PARTITION_MANAGER_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
#include <stdint.h>

/* ---- Type / subtype enums ---- */
typedef enum {
    PARTITION_TYPE_BOOTLOADER = 0,
    PARTITION_TYPE_FIRMWARE,
    PARTITION_TYPE_RESOURCE,
    PARTITION_TYPE_FACTORY,
    PARTITION_TYPE_METADATA,
    PARTITION_TYPE_DATA,
    PARTITION_TYPE_MAX,
} partition_type_t;

typedef enum {
    /* bootloader */
    PARTITION_SUBTYPE_BOOT = 0,
    /* firmware */
    PARTITION_SUBTYPE_CP,
    PARTITION_SUBTYPE_AP,
    /* resource */
    PARTITION_SUBTYPE_ALGO,
    PARTITION_SUBTYPE_TONE,
    PARTITION_SUBTYPE_FONT,
    PARTITION_SUBTYPE_UI_ASSETS,
    PARTITION_SUBTYPE_ROMFS,
    /* factory */
    PARTITION_SUBTYPE_MAC,
    PARTITION_SUBTYPE_SN,
    PARTITION_SUBTYPE_CALIB,
    PARTITION_SUBTYPE_LICENSE,
    PARTITION_SUBTYPE_KEY,
    /* metadata */
    PARTITION_SUBTYPE_OTA_DATA,
    PARTITION_SUBTYPE_BOOT_FLAG,
    PARTITION_SUBTYPE_PART_TABLE,
    /* data */
    PARTITION_SUBTYPE_SETTINGS,
    PARTITION_SUBTYPE_USERDATA,
    PARTITION_SUBTYPE_DIAGNOSTIC,
    PARTITION_SUBTYPE_MAX,
} partition_subtype_t;

typedef enum {
    PARTITION_STORAGE_FLASH = 0,
    PARTITION_STORAGE_EMMC,
    PARTITION_STORAGE_MAX,
} storage_id_t;

typedef enum {
    PARTITION_FORMAT_RAW = 0,
    PARTITION_FORMAT_FAT32,
    PARTITION_FORMAT_LITTLEFS,
    PARTITION_FORMAT_ROMFS,
    PARTITION_FORMAT_NVS,
    PARTITION_FORMAT_FCB,
    PARTITION_FORMAT_MAX,
} format_id_t;

/* ---- Attribute bitmask ---- */
#define PARTITION_ATTR_RO      (1u << 0)
#define PARTITION_ATTR_RW      (1u << 1)
#define PARTITION_ATTR_OTA     (1u << 2)
#define PARTITION_ATTR_SLOT_A  (1u << 3)
#define PARTITION_ATTR_SLOT_B  (1u << 4)
#define PARTITION_ATTR_SECURE  (1u << 5)

/* ---- Partition descriptor ----
 *
 * offset/size are uint64_t so eMMC/SD partitions larger than 4 GiB (e.g. a
 * 6 GiB user_fs) fit without truncation. Flash partitions are cast down to
 * the SDK flash driver's narrower off_t inside storage_flash.c.
 */
typedef struct {
    const char         *name;
    partition_type_t    type;
    partition_subtype_t subtype;
    storage_id_t        storage;
    uint64_t            offset;
    uint64_t            size;
    uint32_t            attrs;
    format_id_t         format;
    uint8_t             encrypted;
} partition_desc_t;

/* ---- Generated table (declared in partitions_gen.h, defined in partitions_gen.c) ---- */
extern const partition_desc_t g_partitions[];
extern const size_t           g_partitions_count;

/* ---- Iteration callback ---- */
typedef int (*partition_visitor_t)(const partition_desc_t *p, void *ctx);

/* ---- Public API ---- */

/**
 * @brief Register built-in storage backends and validate the table.
 * @return 0 on success, negative errno on failure.
 */
int partition_manager_init(void);

/**
 * @brief Find the unique partition with the given name.
 * @param name NUL-terminated name; must match exactly.
 * @return descriptor pointer, or NULL if not found.
 */
const partition_desc_t *partition_find_by_name(const char *name);

/**
 * @brief Visit every partition in declaration order.
 *        Callback returning non-zero stops iteration.
 */
void partition_foreach(partition_visitor_t cb, void *ctx);

/**
 * @brief Visit partitions matching (type, subtype) in declaration order.
 *        Callback returning non-zero stops iteration.
 */
void partition_foreach_by_type(partition_type_t type,
                               partition_subtype_t subtype,
                               partition_visitor_t cb, void *ctx);

/**
 * @brief Read @p len bytes from offset @p off inside the partition.
 * @return 0 on success, -EINVAL on range error, -ENOENT on missing backend,
 *         or negative backend errno.
 */
int partition_read(const partition_desc_t *p, uint64_t off,
                   void *buf, size_t len);

/**
 * @brief Write @p len bytes to offset @p off inside the partition.
 * @return 0 on success, -EPERM if partition is RO, -EINVAL on range error,
 *         -ENOENT on missing backend, or negative backend errno.
 */
int partition_write(const partition_desc_t *p, uint64_t off,
                    const void *data, size_t len);

/**
 * @brief Erase the entire partition.
 * @return 0 on success, -EROFS if partition is RO, -ENOENT on missing backend,
 *         or negative backend errno.
 */
int partition_erase(const partition_desc_t *p);

#ifdef __cplusplus
}
#endif

#endif /* __PARTITION_MANAGER_H__ */
