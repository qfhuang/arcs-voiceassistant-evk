#ifndef __PCM_FLASH_CHANNEL_H__
#define __PCM_FLASH_CHANNEL_H__

#include <stdbool.h>
#include <stdint.h>
#include "pcm_input_channel.h"

typedef struct {
    uint32_t flash_addr;
    uint32_t data_size;
    uint32_t sample_rate;
    uint32_t frame_bytes;
    uint8_t channels;
    uint8_t bits_per_sample;
    bool loop;
} pcm_flash_channel_config_t;

void pcm_flash_channel_fill_default_config(pcm_flash_channel_config_t *config);
pcm_input_channel_t *pcm_flash_channel_create(const pcm_flash_channel_config_t *config);
void pcm_flash_channel_destroy(pcm_input_channel_t *channel);

#endif
