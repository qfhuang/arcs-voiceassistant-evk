#ifndef __LISTENAI_TONE_UPDATE_H__
#define __LISTENAI_TONE_UPDATE_H__

#include <stdbool.h>
#include <stdint.h>

#define TONE_UPDATE_META_MAGIC   (0x544f4e45U)
#define TONE_UPDATE_META_VERSION (1U)

typedef enum {
    TONE_UPDATE_STATE_IDLE = 0,
    TONE_UPDATE_STATE_DOWNLOADING,
    TONE_UPDATE_STATE_TEMP_READY,
    TONE_UPDATE_STATE_COPYING,
    TONE_UPDATE_STATE_VERIFYING,
} tone_update_state_t;

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t reserved;
    uint32_t state;
    char target_speaker_id[32];
    char target_speaker_name[32];
    uint32_t active_addr;
    uint32_t active_size;
    uint32_t temp_addr;
    uint32_t temp_size;
    uint32_t target_size;
    uint8_t target_md5[16];
    uint8_t temp_valid;
    uint8_t reserved2[3];
    uint8_t temp_md5[16];
    uint32_t crc32;
} tone_update_meta_t;

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t reserved;
    char speaker_id[32];
    char speaker_name[32];
    uint32_t tone_size;
    uint8_t tone_sha256[32];
    uint32_t crc32;
} tone_current_meta_t;

typedef struct {
    char speaker_id[32];
    char speaker_name[32];
} tone_cloud_desc_t;

int tone_update_init(void);
int tone_update_mark_download_start(const tone_cloud_desc_t *cloud_desc,
                                    uint32_t target_size,
                                    const uint8_t target_md5[16]);
int tone_update_mark_temp_ready(uint32_t temp_size, const uint8_t temp_md5[16]);
int tone_update_copy_temp_to_active(void);
int tone_update_recover_if_needed(void);
int tone_update_should_start_by_cloud(const tone_cloud_desc_t *cloud_desc, bool *out_need_update);
int tone_update_commit_current_meta(const tone_cloud_desc_t *cloud_desc,
                                    uint32_t tone_size,
                                    const uint8_t tone_sha256[32]);
int tone_update_abort(void);
uint32_t tone_update_get_active_addr(void);
uint32_t tone_update_get_active_size_limit(void);
uint32_t tone_update_get_temp_addr(void);
uint32_t tone_update_get_temp_size_limit(void);
int tone_update_start_async(const tone_cloud_desc_t *cloud_desc);
bool tone_update_is_busy(void);

#endif
