#include "tone_image.h"

#include <stddef.h>

static uint16_t tone_image_read_u16_le(const uint8_t *buf)
{
    return (uint16_t)buf[0] | ((uint16_t)buf[1] << 8);
}

static uint32_t tone_image_read_u32_le(const uint8_t *buf)
{
    return (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) | ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24);
}

int tone_image_validate_layout(const uint8_t *image,
                               uint32_t image_size,
                               uint16_t max_count,
                               uint16_t *out_count)
{
    uint16_t count;
    uint64_t table_size;
    uint64_t payload_size = 0;
    uint64_t data_offset;
    uint32_t index;

    if (image == NULL || image_size < sizeof(uint16_t)) {
        return -1;
    }

    count = tone_image_read_u16_le(image);
    if (count == 0 || count > max_count) {
        return -1;
    }

    table_size = (uint64_t)count * sizeof(uint32_t);
    data_offset = sizeof(uint16_t) + table_size;
    if (data_offset > image_size) {
        return -1;
    }

    for (index = 0; index < count; ++index) {
        payload_size += tone_image_read_u32_le(image + sizeof(uint16_t) + index * sizeof(uint32_t));
        if (payload_size > ((uint64_t)image_size - data_offset)) {
            return -1;
        }
    }

    if (out_count != NULL) {
        *out_count = count;
    }

    return 0;
}
