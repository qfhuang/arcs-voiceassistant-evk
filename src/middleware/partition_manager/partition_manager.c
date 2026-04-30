/**
 * @file partition_manager.c
 * @brief Runtime partition manager implementation.
 */
#include "partition_manager.h"
#include <string.h>
#include <errno.h>
#include "storage_ops.h"
#include "storage_backends.h"

int partition_manager_init(void)
{
    int rc = 0;
#ifdef CONFIG_PARTITION_MANAGER_FLASH
    rc = storage_flash_register();
    if (rc) return rc;
#endif
#ifdef CONFIG_PARTITION_MANAGER_EMMC
    rc = storage_emmc_register();
    if (rc) return rc;
#endif
    return rc;
}

const partition_desc_t *partition_find_by_name(const char *name)
{
    if (name == NULL)
        return NULL;
    if (name[0] == '\0')
        return NULL;
    for (size_t i = 0; i < g_partitions_count; i++) {
        if (strcmp(g_partitions[i].name, name) == 0)
            return &g_partitions[i];
    }
    return NULL;
}

void partition_foreach(partition_visitor_t cb, void *ctx)
{
    if (cb == NULL) {
        return;
    }
    for (size_t i = 0; i < g_partitions_count; i++) {
        if (cb(&g_partitions[i], ctx) != 0) {
            return;
        }
    }
}

void partition_foreach_by_type(partition_type_t type,
                               partition_subtype_t subtype,
                               partition_visitor_t cb, void *ctx)
{
    if (cb == NULL) {
        return;
    }
    for (size_t i = 0; i < g_partitions_count; i++) {
        const partition_desc_t *p = &g_partitions[i];
        if (p->type == type && p->subtype == subtype) {
            if (cb(p, ctx) != 0) {
                return;
            }
        }
    }
}

int partition_read(const partition_desc_t *p, uint64_t off,
                   void *buf, size_t len)
{
    if (p == NULL || buf == NULL) return -EINVAL;
    if (off + len < off) return -EINVAL;
    if (off + len > p->size) return -EINVAL;
    const struct storage_ops *ops = storage_ops_get(p->storage);
    if (ops == NULL || ops->read == NULL) return -ENOENT;
    return ops->read(p->offset + off, buf, len);
}

int partition_write(const partition_desc_t *p, uint64_t off,
                    const void *data, size_t len)
{
    if (p == NULL || data == NULL) return -EINVAL;
    if (p->attrs & PARTITION_ATTR_RO) return -EPERM;
    if (off + len < off) return -EINVAL;
    if (off + len > p->size) return -EINVAL;
    const struct storage_ops *ops = storage_ops_get(p->storage);
    if (ops == NULL || ops->write == NULL) return -ENOENT;
    return ops->write(p->offset + off, data, len);
}

int partition_erase(const partition_desc_t *p)
{
    if (p == NULL) return -EINVAL;
    if (p->attrs & PARTITION_ATTR_RO) return -EROFS;
    const struct storage_ops *ops = storage_ops_get(p->storage);
    if (ops == NULL || ops->erase == NULL) return -ENOENT;
    return ops->erase(p->offset, p->size);
}
