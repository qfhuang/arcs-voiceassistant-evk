#ifndef __MOCK_STORAGE_H__
#define __MOCK_STORAGE_H__

#include <stddef.h>
#include <stdint.h>
#include "storage_ops.h"

/**
 * @brief Install a mock storage backend for testing.
 * @param id Storage ID (PARTITION_STORAGE_FLASH, PARTITION_STORAGE_EMMC, etc.)
 * @param size Size of the mock storage in bytes.
 */
void mock_storage_install(storage_id_t id, size_t size);

/**
 * @brief Clean up all mock storage backends.
 */
void mock_storage_teardown(void);

/**
 * @brief Get the buffer pointer for a mock storage backend.
 * @param id Storage ID.
 * @return Pointer to the storage buffer, or NULL if not installed.
 */
uint8_t *mock_storage_buf(storage_id_t id);

/**
 * @brief Get the write operation count for a mock storage backend.
 * @param id Storage ID.
 * @return Number of write operations performed.
 */
int mock_storage_write_count(storage_id_t id);

/**
 * @brief Get the erase operation count for a mock storage backend.
 * @param id Storage ID.
 * @return Number of erase operations performed.
 */
int mock_storage_erase_count(storage_id_t id);

#endif /* __MOCK_STORAGE_H__ */
