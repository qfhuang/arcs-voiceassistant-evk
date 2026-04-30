#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const void *mic_data;
    const void *ref_data;
    uint32_t sample_cnt;
} wakeup_audio_in_frame_t;

typedef void (*wakeup_audio_in_frame_cb_t)(const wakeup_audio_in_frame_t *frame, void *user_data);

int wakeup_audio_in_frame_cb_register(wakeup_audio_in_frame_cb_t cb,
                                      void *user_data);
int wakeup_audio_in_frame_cb_unregister(wakeup_audio_in_frame_cb_t cb,
                                        void *user_data);
int wakeup_audio_in_start(void);
void wakeup_audio_in_stop(void);

#ifdef __cplusplus
}
#endif
