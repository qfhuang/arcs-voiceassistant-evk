#include "tone_update_logic.h"

#include <string.h>

static uint32_t tone_update_crc32_update_byte(uint32_t crc, uint8_t byte)
{
    uint32_t index;

    crc ^= byte;
    for (index = 0; index < 8; ++index) {
        crc = (crc & 1U) ? ((crc >> 1) ^ 0xedb88320U) : (crc >> 1);
    }
    return crc;
}

uint32_t tone_update_crc32(const void *data, size_t size)
{
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t crc = 0xffffffffU;
    size_t index;

    if (data == NULL && size != 0U) {
        return 0U;
    }

    for (index = 0; index < size; ++index) {
        crc = tone_update_crc32_update_byte(crc, bytes[index]);
    }

    return crc ^ 0xffffffffU;
}

int tone_update_finalize_blob(void *blob, size_t size, size_t crc_offset)
{
    uint32_t crc;

    if (blob == NULL || crc_offset + sizeof(uint32_t) > size) {
        return -1;
    }

    memset((uint8_t *)blob + crc_offset, 0, sizeof(uint32_t));
    crc = tone_update_crc32(blob, size);
    memcpy((uint8_t *)blob + crc_offset, &crc, sizeof(crc));

    return 0;
}

bool tone_update_validate_blob(const void *blob,
                               size_t size,
                               uint32_t expected_magic,
                               uint16_t expected_version,
                               size_t crc_offset)
{
    uint32_t magic = 0;
    uint16_t version = 0;
    uint32_t saved_crc;
    uint32_t calc_crc;
    uint8_t temp[sizeof(tone_update_meta_t)];

    if (blob == NULL || crc_offset + sizeof(uint32_t) > size || size > sizeof(temp)) {
        return false;
    }

    memcpy(temp, blob, size);
    memcpy(&saved_crc, temp + crc_offset, sizeof(saved_crc));
    memset(temp + crc_offset, 0, sizeof(saved_crc));

    calc_crc = tone_update_crc32(temp, size);
    if (calc_crc != saved_crc) {
        return false;
    }

    memcpy(&magic, blob, sizeof(magic));
    if (magic != expected_magic) {
        return false;
    }

    memcpy(&version, (const uint8_t *)blob + sizeof(uint32_t), sizeof(version));
    if (version != expected_version) {
        return false;
    }

    return true;
}

int tone_update_decide_update(const tone_cloud_desc_t *cloud_desc,
                              bool current_meta_valid,
                              const tone_current_meta_t *current_meta,
                              bool active_image_valid,
                              bool *out_need_update)
{
    if (cloud_desc == NULL || out_need_update == NULL || cloud_desc->speaker_id[0] == '\0') {
        return -1;
    }

    if (!current_meta_valid || current_meta == NULL) {
        *out_need_update = true;
        return 0;
    }

    if (strncmp(current_meta->speaker_id, cloud_desc->speaker_id, sizeof(current_meta->speaker_id)) != 0) {
        *out_need_update = true;
        return 0;
    }

    *out_need_update = !active_image_valid;
    return 0;
}
