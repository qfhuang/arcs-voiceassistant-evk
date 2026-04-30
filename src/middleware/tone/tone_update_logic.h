#ifndef __LISTENAI_TONE_UPDATE_LOGIC_H__
#define __LISTENAI_TONE_UPDATE_LOGIC_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "tone_update.h"

uint32_t tone_update_crc32(const void *data, size_t size);
int tone_update_finalize_blob(void *blob, size_t size, size_t crc_offset);
bool tone_update_validate_blob(const void *blob,
                               size_t size,
                               uint32_t expected_magic,
                               uint16_t expected_version,
                               size_t crc_offset);
int tone_update_decide_update(const tone_cloud_desc_t *cloud_desc,
                              bool current_meta_valid,
                              const tone_current_meta_t *current_meta,
                              bool active_image_valid,
                              bool *out_need_update);

#endif
