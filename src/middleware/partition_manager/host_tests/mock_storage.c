#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include "mock_storage.h"

struct mock_state {
    uint8_t *buf;
    size_t   size;
    int      writes;
    int      erases;
};

static struct mock_state s_state[PARTITION_STORAGE_MAX];
static struct storage_ops s_ops_table[PARTITION_STORAGE_MAX];

static int range_ok(storage_id_t id, uint64_t off, size_t len)
{
    if (s_state[id].buf == NULL) return -ENOENT;
    if (off + len < off) return -EINVAL;
    if (off + len > s_state[id].size) return -EINVAL;
    return 0;
}

#define MAKE_OPS(ID)                                                           \
    static int mock_read_##ID(uint64_t o, void *b, size_t n)                   \
    {                                                                          \
        int rc = range_ok(ID, o, n);                                           \
        if (rc) return rc;                                                     \
        memcpy(b, s_state[ID].buf + o, n);                                     \
        return 0;                                                              \
    }                                                                          \
    static int mock_write_##ID(uint64_t o, const void *d, size_t n)            \
    {                                                                          \
        int rc = range_ok(ID, o, n);                                           \
        if (rc) return rc;                                                     \
        memcpy(s_state[ID].buf + o, d, n);                                     \
        s_state[ID].writes++;                                                  \
        return 0;                                                              \
    }                                                                          \
    static int mock_erase_##ID(uint64_t o, size_t n)                           \
    {                                                                          \
        int rc = range_ok(ID, o, n);                                           \
        if (rc) return rc;                                                     \
        memset(s_state[ID].buf + o, 0xFF, n);                                  \
        s_state[ID].erases++;                                                  \
        return 0;                                                              \
    }

MAKE_OPS(PARTITION_STORAGE_FLASH)
MAKE_OPS(PARTITION_STORAGE_EMMC)

void mock_storage_install(storage_id_t id, size_t size)
{
    s_state[id].buf    = malloc(size);
    s_state[id].size   = size;
    s_state[id].writes = 0;
    s_state[id].erases = 0;
    memset(s_state[id].buf, 0xFF, size);

    switch (id) {
    case PARTITION_STORAGE_FLASH:
        s_ops_table[id].read  = mock_read_PARTITION_STORAGE_FLASH;
        s_ops_table[id].write = mock_write_PARTITION_STORAGE_FLASH;
        s_ops_table[id].erase = mock_erase_PARTITION_STORAGE_FLASH;
        break;
    case PARTITION_STORAGE_EMMC:
        s_ops_table[id].read  = mock_read_PARTITION_STORAGE_EMMC;
        s_ops_table[id].write = mock_write_PARTITION_STORAGE_EMMC;
        s_ops_table[id].erase = mock_erase_PARTITION_STORAGE_EMMC;
        break;
    default:
        return;
    }
    storage_ops_register(id, &s_ops_table[id]);
}

void mock_storage_teardown(void)
{
    for (int i = 0; i < PARTITION_STORAGE_MAX; i++) {
        free(s_state[i].buf);
        s_state[i].buf = NULL;
        s_state[i].size = 0;
        s_state[i].writes = 0;
        s_state[i].erases = 0;
    }
    storage_ops_reset();
}

uint8_t *mock_storage_buf(storage_id_t id)
{
    return (unsigned)id < PARTITION_STORAGE_MAX ? s_state[id].buf : NULL;
}

int mock_storage_write_count(storage_id_t id)
{
    return (unsigned)id < PARTITION_STORAGE_MAX ? s_state[id].writes : 0;
}

int mock_storage_erase_count(storage_id_t id)
{
    return (unsigned)id < PARTITION_STORAGE_MAX ? s_state[id].erases : 0;
}
