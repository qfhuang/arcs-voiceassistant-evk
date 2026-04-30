#include <errno.h>
#include <stddef.h>
#include "storage_ops.h"

static const struct storage_ops *s_registry[PARTITION_STORAGE_MAX];

int storage_ops_register(storage_id_t id, const struct storage_ops *ops)
{
    if ((unsigned)id >= PARTITION_STORAGE_MAX || ops == NULL) {
        return -EINVAL;
    }
    s_registry[id] = ops;
    return 0;
}

const struct storage_ops *storage_ops_get(storage_id_t id)
{
    if ((unsigned)id >= PARTITION_STORAGE_MAX) {
        return NULL;
    }
    return s_registry[id];
}

void storage_ops_reset(void)
{
    for (int i = 0; i < PARTITION_STORAGE_MAX; i++) {
        s_registry[i] = NULL;
    }
}
