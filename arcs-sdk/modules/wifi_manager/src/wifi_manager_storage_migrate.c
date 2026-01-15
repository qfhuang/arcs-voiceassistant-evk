#include <errno.h>

#include "wifi_manager_storage_internal.h"
#include "lisa_kv.h"

int wifi_storage_migrate_load_count(uint32_t *out_count)
{
    int count = 0;

    if (out_count == NULL) {
        return -EINVAL;
    }

    if (lisa_kv_get_int(WIFI_STORAGE_KV_COUNT_KEY, &count) == 0) {
        *out_count = count > 0 ? (uint32_t)count : 0;
        return 0;
    }

    if (lisa_kv_get_int(WIFI_STORAGE_BLOB_COUNT_KEY, &count) == 0) {
        *out_count = count > 0 ? (uint32_t)count : 0;
        return 0;
    }

    *out_count = 0;
    return -ENOENT;
}

int wifi_storage_migrate_load_list(wifi_storage_ctx_t *ctx, wifi_storage_item_t **out_list, uint32_t *out_count)
{
    wifi_storage_item_t *list = NULL;
    uint32_t count = 0;
    int ret;

    ret = wifi_storage_blob_legacy_load_list(ctx, &list, &count);
    if (ret != 0) {
        return ret;
    }

    ret = wifi_storage_kv_save_list(ctx, list, count);
    if (ret != 0) {
        WIFI_STORAGE_FREE(ctx, list);
        return ret;
    }

    if (out_list != NULL) {
        *out_list = list;
    } else {
        WIFI_STORAGE_FREE(ctx, list);
    }
    if (out_count != NULL) {
        *out_count = count;
    }

    return 0;
}

void wifi_storage_migrate_delete_legacy(void)
{
    lisa_kv_del(WIFI_STORAGE_BLOB_COUNT_KEY);
    lisa_kv_del(WIFI_STORAGE_BLOB_LIST_KEY);
}
