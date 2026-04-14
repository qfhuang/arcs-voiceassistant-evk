#include "sha256.h"
#include "Driver_CRYPTO.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include "cache.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    sha256_done_cb_t callback;
    void *user_data;
    void *crypto_res;
    uint8_t *pending_buf;
    uint32_t pending_len;
    uint32_t pending_cap;
    int fed_any;
    int started;
} sha256_ctx_t;

static SemaphoreHandle_t g_boot_sha256_hw_sem;
static SemaphoreHandle_t g_boot_sha256_done_sem;
static int32_t g_boot_sha256_result = CSK_DRIVER_OK;
static int g_boot_sha256_driver_ready;

static int32_t boot_sha256_event_callback(uint32_t event, int32_t result, void *workspace)
{
    BaseType_t higher_priority_task_woken = pdFALSE;

    (void)workspace;

    if (event == CSK_CRYPTO_EVENT_WAIT_BUSY) {
        if (g_boot_sha256_hw_sem == NULL) {
            return CSK_DRIVER_ERROR;
        }
        xSemaphoreTake(g_boot_sha256_hw_sem, portMAX_DELAY);
        return CSK_DRIVER_OK;
    }

    if (event == CSK_CRYPTO_EVENT_FINISHED) {
        if (g_boot_sha256_hw_sem != NULL) {
            xSemaphoreGive(g_boot_sha256_hw_sem);
        }
        return CSK_DRIVER_OK;
    }

    if (event == CSK_CRYPTO_EVENT_WAIT_DONE) {
        if (g_boot_sha256_done_sem == NULL) {
            return CSK_DRIVER_ERROR;
        }
        xSemaphoreTake(g_boot_sha256_done_sem, portMAX_DELAY);
        return g_boot_sha256_result;
    }

    if (event == CSK_CRYPTO_EVENT_DONE) {
        g_boot_sha256_result = result;
        if (g_boot_sha256_done_sem != NULL) {
            xSemaphoreGiveFromISR(g_boot_sha256_done_sem, &higher_priority_task_woken);
            portYIELD_FROM_ISR(higher_priority_task_woken);
        }
        return CSK_DRIVER_OK;
    }

    return CSK_DRIVER_OK;
}

static int boot_sha256_driver_prepare(void *crypto_res)
{
    int32_t ret;

    if (crypto_res == NULL) {
        return -1;
    }

    if (!g_boot_sha256_driver_ready) {
        g_boot_sha256_hw_sem = xSemaphoreCreateBinary();
        g_boot_sha256_done_sem = xSemaphoreCreateBinary();
        if (g_boot_sha256_hw_sem == NULL || g_boot_sha256_done_sem == NULL) {
            return -1;
        }

        xSemaphoreGive(g_boot_sha256_hw_sem);

        ret = CRYPTO_Initialize(crypto_res, boot_sha256_event_callback, NULL);
        if (ret != CSK_DRIVER_OK) {
            return -1;
        }

        g_boot_sha256_driver_ready = 1;
    }

    ret = CRYPTO_PowerControl(crypto_res, CSK_CRYPTO_HW_AES_SHA, CSK_POWER_FULL);
    return ret == CSK_DRIVER_OK ? 0 : -1;
}

static int boot_sha256_reserve_pending(sha256_ctx_t *ctx, uint32_t len)
{
    uint8_t *new_buf;

    if (ctx == NULL) {
        return -1;
    }

    if (len <= ctx->pending_cap) {
        return 0;
    }

    new_buf = realloc(ctx->pending_buf, len);
    if (new_buf == NULL) {
        return -1;
    }

    ctx->pending_buf = new_buf;
    ctx->pending_cap = len;
    return 0;
}

static void boot_sha256_words_to_bytes(const uint32_t words[8], uint8_t out[32])
{
    for (size_t i = 0; i < 8; ++i) {
        out[i * 4 + 0] = (uint8_t)words[i];
        out[i * 4 + 1] = (uint8_t)(words[i] >> 8);
        out[i * 4 + 2] = (uint8_t)(words[i] >> 16);
        out[i * 4 + 3] = (uint8_t)(words[i] >> 24);
    }
}

static int boot_sha256_hash_chunk(sha256_ctx_t *ctx, const uint8_t *data, uint32_t len,
                                  uint8_t out[32], int final_chunk)
{
    uint32_t digest_words[8];
    int32_t ret;

    if (ctx == NULL || data == NULL) {
        return -1;
    }

    /* HSU hash reads memory directly, so dirty cache lines must be written back first. */
    HAL_FlushDCache_by_Addr((uint32_t *)data, len);

    ret = CRYPTO_Hash(ctx->crypto_res, (const uint32_t *)data, len,
                      final_chunk ? digest_words : NULL, ctx->fed_any ? 1 : 0);
    if (ret != CSK_DRIVER_OK) {
        return -1;
    }

    ctx->fed_any = 1;

    if (final_chunk && out != NULL) {
        boot_sha256_words_to_bytes(digest_words, out);
    }

    return 0;
}

void *sha256_init(sha256_done_cb_t callback, void *user_data)
{
    sha256_ctx_t *ctx = malloc(sizeof(sha256_ctx_t));
    if (ctx == NULL) {
        return NULL;
    }

    ctx->callback = callback;
    ctx->user_data = user_data;
    ctx->crypto_res = CRYPTO0();
    ctx->pending_buf = NULL;
    ctx->pending_len = 0;
    ctx->pending_cap = 0;
    ctx->fed_any = 0;
    ctx->started = 0;

    if (boot_sha256_driver_prepare(ctx->crypto_res) != 0) {
        free(ctx);
        return NULL;
    }

    return ctx;
}

int sha256_start(void *ctx)
{
    int32_t ret;

    if (ctx == NULL) {
        return -1;
    }

    sha256_ctx_t *sha_ctx = (sha256_ctx_t *)ctx;

    if (sha_ctx->crypto_res == NULL) {
        return -1;
    }

    ret = CRYPTO_Control(sha_ctx->crypto_res, CSK_CRYPTO_RESET_HASH, 0);
    if (ret != CSK_DRIVER_OK) {
        return -1;
    }

    ret = CRYPTO_Control(sha_ctx->crypto_res, CSK_CRYPTO_SET_HASH_MODE, CSK_CRYPTO_HASH_SHA256);
    if (ret != CSK_DRIVER_OK) {
        return -1;
    }

    sha_ctx->pending_len = 0;
    sha_ctx->fed_any = 0;
    sha_ctx->started = 1;
    return 0;
}

int sha256_update(void *ctx, const void *data, uint32_t len)
{
    if (ctx == NULL || data == NULL) {
        return -1;
    }

    sha256_ctx_t *sha_ctx = (sha256_ctx_t *)ctx;

    if (!sha_ctx->started) {
        return -1;
    }

    if (len == 0) {
        if (sha_ctx->callback) {
            sha_ctx->callback(ctx, data, len, sha_ctx->user_data);
        }
        return 0;
    }

    if (sha_ctx->pending_len != 0 &&
        boot_sha256_hash_chunk(sha_ctx, sha_ctx->pending_buf, sha_ctx->pending_len, NULL, 0) != 0) {
        return -1;
    }

    if (boot_sha256_reserve_pending(sha_ctx, len) != 0) {
        return -1;
    }

    memcpy(sha_ctx->pending_buf, data, len);
    sha_ctx->pending_len = len;

    if (sha_ctx->callback) {
        sha_ctx->callback(ctx, data, len, sha_ctx->user_data);
    }

    return 0;
}

int sha256_final(void *ctx, uint8_t out[32])
{
    if (ctx == NULL || out == NULL) {
        return -1;
    }

    sha256_ctx_t *sha_ctx = (sha256_ctx_t *)ctx;

    if (!sha_ctx->started) {
        return -1;
    }

    if (sha_ctx->pending_len == 0) {
        static const uint8_t empty_sha256[32] = {
            0xe3, 0xb0, 0xc4, 0x42, 0x98, 0xfc, 0x1c, 0x14,
            0x9a, 0xfb, 0xf4, 0xc8, 0x99, 0x6f, 0xb9, 0x24,
            0x27, 0xae, 0x41, 0xe4, 0x64, 0x9b, 0x93, 0x4c,
            0xa4, 0x95, 0x99, 0x1b, 0x78, 0x52, 0xb8, 0x55,
        };

        if (sha_ctx->fed_any) {
            return -1;
        }

        memcpy(out, empty_sha256, sizeof(empty_sha256));
        sha_ctx->started = 0;
        return 0;
    }

    if (boot_sha256_hash_chunk(sha_ctx, sha_ctx->pending_buf, sha_ctx->pending_len, out, 1) != 0) {
        return -1;
    }

    sha_ctx->pending_len = 0;
    sha_ctx->started = 0;
    return 0;
}

void sha256_free(void *ctx)
{
    sha256_ctx_t *sha_ctx;

    if (ctx == NULL) {
        return;
    }

    sha_ctx = (sha256_ctx_t *)ctx;
    if (sha_ctx->crypto_res != NULL) {
        (void)CRYPTO_PowerControl(sha_ctx->crypto_res, CSK_CRYPTO_HW_AES_SHA, CSK_POWER_OFF);
    }

    free(sha_ctx->pending_buf);
    free(ctx);
}
