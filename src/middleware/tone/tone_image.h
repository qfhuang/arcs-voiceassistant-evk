#ifndef __LISTENAI_TONE_IMAGE_H__
#define __LISTENAI_TONE_IMAGE_H__

#include <stdint.h>

int tone_image_validate_layout(const uint8_t *image,
                               uint32_t image_size,
                               uint16_t max_count,
                               uint16_t *out_count);

#endif
