#ifndef TUNNER_AUDIO_PLAY_H
#define TUNNER_AUDIO_PLAY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int tunner_audio_play_init(void);
int tunner_audio_play_prepare(uint32_t sample_rate);
int tunner_audio_play_write(const void *data, uint32_t len, uint32_t sample_rate);
int tunner_audio_direct_prepare(uint32_t sample_rate);
int tunner_audio_direct_write(const void *data, uint32_t len, uint32_t sample_rate);
void tunner_audio_play_pcm_output(char *data, int size);
int tunner_audio_play_stop(void);
int tunner_audio_play_drain(uint32_t timeout_ms);
void tunner_audio_play_deinit(void);

#ifdef __cplusplus
}
#endif

#endif
