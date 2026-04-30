/**
 * @file storage_ops.h
 * @brief Pluggable storage backend vtable for partition_manager.
 */
#ifndef __PARTITION_STORAGE_OPS_H__
#define __PARTITION_STORAGE_OPS_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stddef.h>
#include "partition_manager.h"

struct storage_ops {
    int (*read)(uint64_t off, void *buf, size_t len);
    int (*write)(uint64_t off, const void *data, size_t len);
    int (*erase)(uint64_t off, size_t len);
};

int storage_ops_register(storage_id_t id, const struct storage_ops *ops);
const struct storage_ops *storage_ops_get(storage_id_t id);
void storage_ops_reset(void);

#ifdef __cplusplus
}
#endif

#endif /* __PARTITION_STORAGE_OPS_H__ */
