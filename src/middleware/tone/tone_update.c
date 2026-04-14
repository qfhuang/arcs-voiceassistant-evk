#include "tone_update.h"

#include <string.h>

#include "app_tone.h"
#include "app_player.h"
#include "tone_update_logic.h"
#include "lisa_device.h"
#include "lisa_flash.h"
#include "lisa_kv.h"
#include "lisa_log.h"
#include "lisa_mem.h"
#include "mbedtls/md5.h"
#include "mbedtls/sha256.h"

#define TAG "tone.update"

#define TONE_FLASH_BASE_ADDR           (0x30000000U)
#define TONE_UPDATE_COPY_CHUNK         (4096U)
#define TONE_UPDATE_HASH_READ_CHUNK    (256U)
#define TONE_UPDATE_DIAG_TABLE_ITEMS   (4U)
#define TONE_UPDATE_DIAG_HEAD_BYTES    (sizeof(uint16_t) + (TONE_UPDATE_DIAG_TABLE_ITEMS * sizeof(uint32_t)))
#define TONE_UPDATE_TEMP_ADDR_FALLBACK (0x30200000U)
#define TONE_UPDATE_TEMP_SIZE_FALLBACK (0x00100000U)

#ifndef CONFIG_TONE_ACTIVE_ADDR
#define CONFIG_TONE_ACTIVE_ADDR APP_TONE_DEFAULT_ADDR
#endif

#ifndef CONFIG_TONE_ACTIVE_SIZE
#define CONFIG_TONE_ACTIVE_SIZE APP_TONE_DEFAULT_IMAGE_SIZE
#endif

#ifndef CONFIG_TONE_TEMP_ADDR
#define CONFIG_TONE_TEMP_ADDR TONE_UPDATE_TEMP_ADDR_FALLBACK
#endif

#ifndef CONFIG_TONE_TEMP_SIZE
#define CONFIG_TONE_TEMP_SIZE TONE_UPDATE_TEMP_SIZE_FALLBACK
#endif

#ifndef CONFIG_TONE_UPDATE_META_KV_KEY
#define CONFIG_TONE_UPDATE_META_KV_KEY "tone.update.meta"
#endif

#ifndef CONFIG_TONE_CURRENT_META_KV_KEY
#define CONFIG_TONE_CURRENT_META_KV_KEY "tone.current.meta"
#endif

static lisa_device_t *tone_update_get_flash(void);

static uint32_t tone_update_align_up(uint32_t value, uint32_t align)
{
    if (align == 0U) {
        return value;
    }

    return (value + align - 1U) / align * align;
}

static uint32_t tone_update_addr_to_offset(uint32_t addr)
{
    return addr - TONE_FLASH_BASE_ADDR;
}

static void tone_update_md5_to_hex(const uint8_t md5[16], char out[33])
{
    static const char hex[] = "0123456789abcdef";
    size_t index;

    if (md5 == NULL || out == NULL) {
        return;
    }

    for (index = 0; index < 16U; ++index) {
        out[index * 2U] = hex[(md5[index] >> 4U) & 0x0fU];
        out[index * 2U + 1U] = hex[md5[index] & 0x0fU];
    }
    out[32] = '\0';
}

static uint16_t tone_update_read_u16_le(const uint8_t *buf)
{
    return (uint16_t)buf[0] | ((uint16_t)buf[1] << 8);
}

static uint32_t tone_update_read_u32_le(const uint8_t *buf)
{
    return (uint32_t)buf[0] |
           ((uint32_t)buf[1] << 8) |
           ((uint32_t)buf[2] << 16) |
           ((uint32_t)buf[3] << 24);
}

static void tone_update_log_image_head_bytes(const char *label, const uint8_t *buf, uint32_t len)
{
    uint16_t count = 0U;
    uint32_t lens[TONE_UPDATE_DIAG_TABLE_ITEMS] = {0};
    uint32_t item_count = 0U;
    uint32_t index;

    if (label == NULL || buf == NULL || len == 0U) {
        return;
    }

    if (len >= sizeof(uint16_t)) {
        count = tone_update_read_u16_le(buf);
        item_count = (len - sizeof(uint16_t)) / sizeof(uint32_t);
        if (item_count > TONE_UPDATE_DIAG_TABLE_ITEMS) {
            item_count = TONE_UPDATE_DIAG_TABLE_ITEMS;
        }

        for (index = 0U; index < item_count; ++index) {
            lens[index] = tone_update_read_u32_le(buf + sizeof(uint16_t) + index * sizeof(uint32_t));
        }
    }

    LOGI("%s head bytes=%u count=%u lens=[%u,%u,%u,%u]",
         label,
         (unsigned int)len,
         (unsigned int)count,
         (unsigned int)lens[0],
         (unsigned int)lens[1],
         (unsigned int)lens[2],
         (unsigned int)lens[3]);
}

static void tone_update_log_mapped_image_head(const char *label, uint32_t addr, uint32_t size)
{
    uint32_t head_len = size;

    if (size == 0U) {
        LOGI("%s head bytes=0 count=0 lens=[0,0,0,0]", label);
        return;
    }

    if (head_len > TONE_UPDATE_DIAG_HEAD_BYTES) {
        head_len = TONE_UPDATE_DIAG_HEAD_BYTES;
    }

    tone_update_log_image_head_bytes(label, (const uint8_t *)(uintptr_t)addr, head_len);
}

static void tone_update_log_flash_image_head(const char *label, uint32_t addr, uint32_t size)
{
    lisa_device_t *flash;
    uint8_t head[TONE_UPDATE_DIAG_HEAD_BYTES] = {0};
    uint32_t head_len = size;

    if (label == NULL) {
        return;
    }

    if (size == 0U) {
        LOGI("%s flash head bytes=0 count=0 lens=[0,0,0,0]", label);
        return;
    }

    if (head_len > sizeof(head)) {
        head_len = sizeof(head);
    }

    flash = tone_update_get_flash();
    if (flash == NULL) {
        LOGW("%s flash head unavailable, flash not ready", label);
        return;
    }

    if (lisa_flash_read(flash, tone_update_addr_to_offset(addr), head, head_len) != 0) {
        LOGW("%s flash head read failed, addr=0x%08x, bytes=%u",
             label,
             (unsigned int)addr,
             (unsigned int)head_len);
        return;
    }

    tone_update_log_image_head_bytes(label, head, head_len);
}

static int tone_update_store_blob(const char *key, void *blob, size_t size, size_t crc_offset)
{
    if (tone_update_finalize_blob(blob, size, crc_offset) != 0) {
        return -1;
    }

    return lisa_kv_set_blob(key, (uint8_t *)blob, (int)size);
}

static int tone_update_load_blob(const char *key,
                                 void *blob,
                                 size_t size,
                                 uint32_t expected_magic,
                                 uint16_t expected_version,
                                 size_t crc_offset)
{
    uint8_t *raw = NULL;
    int raw_len = 0;
    int ret;

    ret = lisa_kv_get_blob(key, &raw, &raw_len);
    if (ret != 0) {
        return -1;
    }

    if (raw_len != (int)size ||
        !tone_update_validate_blob(raw, size, expected_magic, expected_version, crc_offset)) {
        lisa_kv_free(raw);
        return -1;
    }

    memcpy(blob, raw, size);
    lisa_kv_free(raw);
    return 0;
}

static int tone_update_meta_load(tone_update_meta_t *meta)
{
    return tone_update_load_blob(CONFIG_TONE_UPDATE_META_KV_KEY,
                                 meta,
                                 sizeof(*meta),
                                 TONE_UPDATE_META_MAGIC,
                                 TONE_UPDATE_META_VERSION,
                                 offsetof(tone_update_meta_t, crc32));
}

static int tone_update_meta_store(tone_update_meta_t *meta)
{
    return tone_update_store_blob(CONFIG_TONE_UPDATE_META_KV_KEY,
                                  meta,
                                  sizeof(*meta),
                                  offsetof(tone_update_meta_t, crc32));
}

static int tone_update_meta_clear(void)
{
    return lisa_kv_del(CONFIG_TONE_UPDATE_META_KV_KEY);
}

static int tone_update_current_meta_load(tone_current_meta_t *meta)
{
    return tone_update_load_blob(CONFIG_TONE_CURRENT_META_KV_KEY,
                                 meta,
                                 sizeof(*meta),
                                 TONE_UPDATE_META_MAGIC,
                                 TONE_UPDATE_META_VERSION,
                                 offsetof(tone_current_meta_t, crc32));
}

static int tone_update_current_meta_store(tone_current_meta_t *meta)
{
    return tone_update_store_blob(CONFIG_TONE_CURRENT_META_KV_KEY,
                                  meta,
                                  sizeof(*meta),
                                  offsetof(tone_current_meta_t, crc32));
}

static int tone_update_hash_region_md5(uint32_t addr, uint32_t size, uint8_t out_md5[16])
{
    mbedtls_md5_context ctx;

    if (out_md5 == NULL) {
        return -1;
    }

    mbedtls_md5_init(&ctx);
    mbedtls_md5_starts(&ctx);
    mbedtls_md5_update(&ctx, (const uint8_t *)(uintptr_t)addr, size);
    mbedtls_md5_finish(&ctx, out_md5);
    mbedtls_md5_free(&ctx);
    return 0;
}

static int tone_update_hash_region_md5_via_flash(uint32_t addr, uint32_t size, uint8_t out_md5[16])
{
    lisa_device_t *flash;
    mbedtls_md5_context ctx;
    uint8_t buf[TONE_UPDATE_HASH_READ_CHUNK];
    uint32_t offset = 0U;

    if (size == 0U || out_md5 == NULL) {
        return -1;
    }

    flash = tone_update_get_flash();
    if (flash == NULL) {
        return -1;
    }

    mbedtls_md5_init(&ctx);
    mbedtls_md5_starts(&ctx);

    while (offset < size) {
        uint32_t chunk = size - offset;

        if (chunk > sizeof(buf)) {
            chunk = sizeof(buf);
        }

        if (lisa_flash_read(flash, tone_update_addr_to_offset(addr + offset), buf, chunk) != 0) {
            mbedtls_md5_free(&ctx);
            return -1;
        }

        mbedtls_md5_update(&ctx, buf, chunk);
        offset += chunk;
    }

    mbedtls_md5_finish(&ctx, out_md5);
    mbedtls_md5_free(&ctx);
    return 0;
}

static int tone_update_hash_region_sha256(uint32_t addr, uint32_t size, uint8_t out_sha256[32])
{
    mbedtls_sha256_context ctx;

    if (out_sha256 == NULL) {
        return -1;
    }

    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts(&ctx, 0);
    mbedtls_sha256_update(&ctx, (const uint8_t *)(uintptr_t)addr, size);
    mbedtls_sha256_finish(&ctx, out_sha256);
    mbedtls_sha256_free(&ctx);
    return 0;
}

static int tone_update_region_md5_matches(uint32_t addr, uint32_t size, const uint8_t expected_md5[16])
{
    uint8_t actual_md5[16];
    uint8_t flash_md5[16];
    char expected_hex[33];
    char actual_hex[33];
    char flash_hex[33];

    if (expected_md5 == NULL) {
        LOGE("expected tone md5 is null, addr=0x%08x, size=%u", (unsigned int)addr, (unsigned int)size);
        return -1;
    }

    if (tone_update_hash_region_md5(addr, size, actual_md5) != 0) {
        LOGE("hash tone region md5 failed, addr=0x%08x, size=%u", (unsigned int)addr, (unsigned int)size);
        return -1;
    }

    if (memcmp(actual_md5, expected_md5, sizeof(actual_md5)) == 0) {
        return 0;
    }

    tone_update_md5_to_hex(expected_md5, expected_hex);
    tone_update_md5_to_hex(actual_md5, actual_hex);
    LOGE("tone region md5 mismatch, addr=0x%08x, size=%u, expected=%s, mapped=%s",
         (unsigned int)addr,
         (unsigned int)size,
         expected_hex,
         actual_hex);

    if (tone_update_hash_region_md5_via_flash(addr, size, flash_md5) == 0) {
        tone_update_md5_to_hex(flash_md5, flash_hex);
        LOGI("tone region flash-read md5, addr=0x%08x, size=%u, flash=%s",
             (unsigned int)addr,
             (unsigned int)size,
             flash_hex);
    } else {
        LOGW("hash tone region md5 via flash failed, addr=0x%08x, size=%u",
             (unsigned int)addr,
             (unsigned int)size);
    }

    return -1;
}

static int tone_update_region_sha256_matches(uint32_t addr, uint32_t size, const uint8_t expected_sha256[32])
{
    uint8_t actual_sha256[32];

    if (expected_sha256 == NULL) {
        return -1;
    }

    if (tone_update_hash_region_sha256(addr, size, actual_sha256) != 0) {
        return -1;
    }

    return memcmp(actual_sha256, expected_sha256, sizeof(actual_sha256)) == 0 ? 0 : -1;
}

static int tone_update_verify_temp_image(uint32_t temp_addr,
                                         uint32_t temp_size,
                                         const uint8_t expected_md5[16])
{
    uint16_t tone_count = 0U;

    if (temp_size == 0U || temp_size > CONFIG_TONE_TEMP_SIZE) {
        LOGE("tone temp size invalid, addr=0x%08x, size=%u, limit=%u",
             (unsigned int)temp_addr,
             (unsigned int)temp_size,
             (unsigned int)CONFIG_TONE_TEMP_SIZE);
        return -1;
    }

    if (tone_update_region_md5_matches(temp_addr, temp_size, expected_md5) != 0) {
        tone_update_log_mapped_image_head("tone temp mapped", temp_addr, temp_size);
        tone_update_log_flash_image_head("tone temp flash", temp_addr, temp_size);
        return -1;
    }

    if (app_tone_validate_image(temp_addr, temp_size, &tone_count) != 0) {
        LOGE("tone temp image layout invalid, addr=0x%08x, size=%u",
             (unsigned int)temp_addr,
             (unsigned int)temp_size);
        tone_update_log_mapped_image_head("tone temp mapped", temp_addr, temp_size);
        tone_update_log_flash_image_head("tone temp flash", temp_addr, temp_size);
        return -1;
    }

    LOGI("tone temp image verified, addr=0x%08x, size=%u, count=%u",
         (unsigned int)temp_addr,
         (unsigned int)temp_size,
         (unsigned int)tone_count);
    return 0;
}

static int tone_update_active_image_matches_current(const tone_current_meta_t *meta)
{
    if (meta == NULL || meta->tone_size == 0U || meta->tone_size > CONFIG_TONE_ACTIVE_SIZE) {
        return -1;
    }

    if (app_tone_validate_image(CONFIG_TONE_ACTIVE_ADDR, meta->tone_size, NULL) != 0) {
        return -1;
    }

    return tone_update_region_sha256_matches(CONFIG_TONE_ACTIVE_ADDR, meta->tone_size, meta->tone_sha256);
}

static lisa_device_t *tone_update_get_flash(void)
{
    lisa_device_t *flash = lisa_device_get("flash0");
    if (flash == NULL || !lisa_device_ready(flash)) {
        return NULL;
    }
    return flash;
}

static int tone_update_copy_region(lisa_device_t *flash,
                                   uint32_t dst_addr,
                                   uint32_t src_addr,
                                   uint32_t size)
{
    const lisa_flash_parameters_t *params;
    const lisa_flash_pages_layout_t *layout;
    uint8_t *buffer = NULL;
    size_t layout_size = 0;
    uint32_t erase_size;
    uint32_t erase_block;
    uint32_t write_block;
    uint32_t erase_value;
    uint32_t copied = 0;
    int ret = -1;

    params = lisa_flash_get_parameters(flash);
    layout = lisa_flash_page_layout(flash, &layout_size);
    erase_block = (layout != NULL && layout_size > 0U) ? (uint32_t)layout[0].pages_size : TONE_UPDATE_COPY_CHUNK;
    write_block = (params != NULL) ? (uint32_t)lisa_flash_params_get_write_block_size(params) : 1U;
    erase_value = (params != NULL) ? (uint32_t)lisa_flash_params_get_erase_value(params) : 0xffU;
    if (erase_block == 0U) {
        erase_block = TONE_UPDATE_COPY_CHUNK;
    }
    if (write_block == 0U) {
        write_block = 1U;
    }
    erase_size = tone_update_align_up(size, erase_block);

    buffer = lisa_mem_alloc(TONE_UPDATE_COPY_CHUNK + write_block);
    if (buffer == NULL) {
        return -1;
    }

    if (lisa_flash_erase(flash, tone_update_addr_to_offset(dst_addr), erase_size) != 0) {
        goto out;
    }

    while (copied < size) {
        uint32_t chunk = size - copied;
        uint32_t write_len;

        if (chunk > TONE_UPDATE_COPY_CHUNK) {
            chunk = TONE_UPDATE_COPY_CHUNK;
        }

        write_len = tone_update_align_up(chunk, write_block);
        memcpy(buffer, (const void *)(uintptr_t)(src_addr + copied), chunk);
        if (write_len > chunk) {
            memset(buffer + chunk, (int)erase_value, write_len - chunk);
        }

        if (lisa_flash_write(flash, tone_update_addr_to_offset(dst_addr + copied), buffer, write_len) != 0) {
            goto out;
        }

        copied += chunk;
    }

    ret = 0;

out:
    lisa_mem_free(buffer);
    return ret;
}

int tone_update_init(void)
{
    return 0;
}

int tone_update_mark_download_start(const tone_cloud_desc_t *cloud_desc,
                                    uint32_t target_size,
                                    const uint8_t target_md5[16])
{
    tone_update_meta_t meta;

    if (cloud_desc == NULL || cloud_desc->speaker_id[0] == '\0' || target_md5 == NULL || target_size == 0U) {
        return -1;
    }

    memset(&meta, 0, sizeof(meta));
    meta.magic = TONE_UPDATE_META_MAGIC;
    meta.version = TONE_UPDATE_META_VERSION;
    meta.state = TONE_UPDATE_STATE_DOWNLOADING;
    strncpy(meta.target_speaker_id, cloud_desc->speaker_id, sizeof(meta.target_speaker_id) - 1U);
    strncpy(meta.target_speaker_name, cloud_desc->speaker_name, sizeof(meta.target_speaker_name) - 1U);
    meta.active_addr = CONFIG_TONE_ACTIVE_ADDR;
    meta.active_size = CONFIG_TONE_ACTIVE_SIZE;
    meta.temp_addr = CONFIG_TONE_TEMP_ADDR;
    meta.temp_size = CONFIG_TONE_TEMP_SIZE;
    meta.target_size = target_size;
    memcpy(meta.target_md5, target_md5, sizeof(meta.target_md5));

    return tone_update_meta_store(&meta);
}

int tone_update_mark_temp_ready(uint32_t temp_size, const uint8_t temp_md5[16])
{
    tone_update_meta_t meta;
    char target_md5_hex[33];
    char temp_md5_hex[33];

    if (temp_md5 == NULL) {
        LOGE("mark tone temp ready failed: temp_md5 is null");
        return -1;
    }

    if (tone_update_meta_load(&meta) != 0) {
        LOGE("mark tone temp ready failed: load update meta failed");
        return -1;
    }

    tone_update_md5_to_hex(meta.target_md5, target_md5_hex);
    tone_update_md5_to_hex(temp_md5, temp_md5_hex);
    LOGI("mark tone temp ready: temp_addr=0x%08x temp_size=%u target_size=%u temp_limit=%u temp_md5=%s target_md5=%s",
         (unsigned int)meta.temp_addr,
         (unsigned int)temp_size,
         (unsigned int)meta.target_size,
         (unsigned int)meta.temp_size,
         temp_md5_hex,
         target_md5_hex);

    if (temp_size != meta.target_size) {
        LOGW("tone temp size differs from target, temp_size=%u, target_size=%u",
             (unsigned int)temp_size,
             (unsigned int)meta.target_size);
    }

    if (tone_update_verify_temp_image(meta.temp_addr, temp_size, meta.target_md5) != 0) {
        LOGE("verify tone temp image failed, temp_addr=0x%08x, temp_size=%u",
             (unsigned int)meta.temp_addr,
             (unsigned int)temp_size);
        return -1;
    }

    meta.state = TONE_UPDATE_STATE_TEMP_READY;
    meta.temp_valid = 1U;
    memcpy(meta.temp_md5, temp_md5, sizeof(meta.temp_md5));

    if (tone_update_meta_store(&meta) != 0) {
        LOGE("store tone update meta failed after temp ready");
        return -1;
    }

    return 0;
}

int tone_update_commit_current_meta(const tone_cloud_desc_t *cloud_desc,
                                    uint32_t tone_size,
                                    const uint8_t tone_sha256[32])
{
    tone_current_meta_t meta;

    if (cloud_desc == NULL || cloud_desc->speaker_id[0] == '\0' || tone_sha256 == NULL || tone_size == 0U) {
        return -1;
    }

    memset(&meta, 0, sizeof(meta));
    meta.magic = TONE_UPDATE_META_MAGIC;
    meta.version = TONE_UPDATE_META_VERSION;
    strncpy(meta.speaker_id, cloud_desc->speaker_id, sizeof(meta.speaker_id) - 1U);
    strncpy(meta.speaker_name, cloud_desc->speaker_name, sizeof(meta.speaker_name) - 1U);
    meta.tone_size = tone_size;
    memcpy(meta.tone_sha256, tone_sha256, sizeof(meta.tone_sha256));

    return tone_update_current_meta_store(&meta);
}

int tone_update_abort(void)
{
    return tone_update_meta_clear();
}

uint32_t tone_update_get_active_addr(void)
{
    return CONFIG_TONE_ACTIVE_ADDR;
}

uint32_t tone_update_get_active_size_limit(void)
{
    return CONFIG_TONE_ACTIVE_SIZE;
}

uint32_t tone_update_get_temp_addr(void)
{
    return CONFIG_TONE_TEMP_ADDR;
}

uint32_t tone_update_get_temp_size_limit(void)
{
    return CONFIG_TONE_TEMP_SIZE;
}

int tone_update_copy_temp_to_active(void)
{
    tone_update_meta_t meta;
    tone_cloud_desc_t cloud_desc;
    lisa_device_t *flash;
    uint8_t sha256[32];

    if (tone_update_meta_load(&meta) != 0) {
        return -1;
    }

    if (meta.target_size == 0U || meta.target_size > meta.active_size || meta.target_size > meta.temp_size) {
        return -1;
    }

    if (!meta.temp_valid || tone_update_verify_temp_image(meta.temp_addr, meta.target_size, meta.target_md5) != 0) {
        return -1;
    }

    flash = tone_update_get_flash();
    if (flash == NULL) {
        return -1;
    }

    meta.state = TONE_UPDATE_STATE_COPYING;
    if (tone_update_meta_store(&meta) != 0) {
        return -1;
    }

    app_player_stop_sync(PLAYER_T_TONE);

    if (tone_update_copy_region(flash, meta.active_addr, meta.temp_addr, meta.target_size) != 0) {
        return -1;
    }

    meta.state = TONE_UPDATE_STATE_VERIFYING;
    if (tone_update_meta_store(&meta) != 0) {
        return -1;
    }

    if (tone_update_region_md5_matches(meta.active_addr, meta.target_size, meta.target_md5) != 0) {
        return -1;
    }

    if (app_tone_validate_image(meta.active_addr, meta.target_size, NULL) != 0) {
        return -1;
    }

    if (tone_update_hash_region_sha256(meta.active_addr, meta.target_size, sha256) != 0) {
        return -1;
    }

    memset(&cloud_desc, 0, sizeof(cloud_desc));
    strncpy(cloud_desc.speaker_id, meta.target_speaker_id, sizeof(cloud_desc.speaker_id) - 1U);
    strncpy(cloud_desc.speaker_name, meta.target_speaker_name, sizeof(cloud_desc.speaker_name) - 1U);

    if (tone_update_commit_current_meta(&cloud_desc, meta.target_size, sha256) != 0) {
        return -1;
    }

    if (app_tone_init_ex(meta.active_addr, meta.target_size) != 0) {
        LOGW("reload updated tone image failed");
    }

    return tone_update_meta_clear();
}

int tone_update_recover_if_needed(void)
{
    tone_update_meta_t meta;
    tone_cloud_desc_t cloud_desc;
    uint8_t sha256[32];

    if (tone_update_meta_load(&meta) != 0) {
        return 0;
    }

    if (meta.state == TONE_UPDATE_STATE_IDLE) {
        return tone_update_meta_clear();
    }

    if (meta.target_size == 0U || meta.target_size > meta.active_size || meta.target_size > meta.temp_size) {
        tone_update_meta_clear();
        return -1;
    }

    if (tone_update_region_md5_matches(meta.active_addr, meta.target_size, meta.target_md5) == 0 &&
        app_tone_validate_image(meta.active_addr, meta.target_size, NULL) == 0 &&
        tone_update_hash_region_sha256(meta.active_addr, meta.target_size, sha256) == 0) {
        memset(&cloud_desc, 0, sizeof(cloud_desc));
        strncpy(cloud_desc.speaker_id, meta.target_speaker_id, sizeof(cloud_desc.speaker_id) - 1U);
        strncpy(cloud_desc.speaker_name, meta.target_speaker_name, sizeof(cloud_desc.speaker_name) - 1U);
        if (tone_update_commit_current_meta(&cloud_desc, meta.target_size, sha256) == 0) {
            return tone_update_meta_clear();
        }
    }

    if (!meta.temp_valid) {
        tone_update_meta_clear();
        return -1;
    }

    return tone_update_copy_temp_to_active();
}

int tone_update_should_start_by_cloud(const tone_cloud_desc_t *cloud_desc, bool *out_need_update)
{
    tone_current_meta_t current_meta;
    bool current_meta_valid = false;
    bool active_image_valid = false;

    if (cloud_desc == NULL || out_need_update == NULL) {
        return -1;
    }

    if (tone_update_current_meta_load(&current_meta) == 0) {
        current_meta_valid = true;
        active_image_valid = (tone_update_active_image_matches_current(&current_meta) == 0);
    }

    return tone_update_decide_update(cloud_desc,
                                     current_meta_valid,
                                     current_meta_valid ? &current_meta : NULL,
                                     active_image_valid,
                                     out_need_update);
}

bool tone_update_is_busy(void)
{
    tone_update_meta_t meta;

    if (tone_update_meta_load(&meta) != 0) {
        return false;
    }

    return meta.state != TONE_UPDATE_STATE_IDLE;
}

#if !defined(CONFIG_TONE_RUNTIME_UPDATE)
__attribute__((weak)) int tone_update_start_async(const tone_cloud_desc_t *cloud_desc)
{
    (void)cloud_desc;
    LOGW("tone runtime update is disabled");
    return -1;
}
#endif
