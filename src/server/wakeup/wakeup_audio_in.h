#pragma once

#include <stdbool.h>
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

typedef struct {
    void *audio_dev;
    wakeup_audio_in_frame_cb_t frame_cb;
    void *frame_cb_user_data;
    bool active;
    bool callback_registered;
    bool acmf_registered;
    bool record_started;
    bool play_started;
} wakeup_audio_in_ctx_t;

int wakeup_audio_in_frame_cb_register(wakeup_audio_in_ctx_t *ctx,
                                      wakeup_audio_in_frame_cb_t cb,
                                      void *user_data);
int wakeup_audio_in_frame_cb_unregister(wakeup_audio_in_ctx_t *ctx,
                                        wakeup_audio_in_frame_cb_t cb,
                                        void *user_data);
int wakeup_audio_in_start(wakeup_audio_in_ctx_t *ctx);
void wakeup_audio_in_stop(wakeup_audio_in_ctx_t *ctx);

#ifdef __cplusplus
}
#endif
