#ifndef __LISTENAI_PCM_STREAM_PLAYER_H__
#define __LISTENAI_PCM_STREAM_PLAYER_H__

#include <stdint.h>
#include "listen_audiomgr.h"

typedef struct pcm_stream_player_s pcm_stream_player_t;

typedef struct {
    void (*on_focus_state)(focus_state_e state, int by_which);
    void (*on_play_state)(uint16_t state);
} pcm_stream_player_callback_t;

typedef struct pcm_stream_player_config_s {
    int id;
    char *name;
    int priority;
    int capture_ids[MAX_CAPTURE_COUNT];
    int capture_count;
} pcm_stream_player_config_t;

pcm_stream_player_t *listen_pcm_stream_player_create(pcm_stream_player_config_t *config,
                                                     listen_audiomgr_t *audio_mgr);
void listen_pcm_stream_player_destroy(pcm_stream_player_t *handle);

int listen_pcm_stream_player_start(pcm_stream_player_t *handle, uint32_t sample_rate);
int listen_pcm_stream_player_write(pcm_stream_player_t *handle,
                                   const uint8_t *data,
                                   uint32_t size,
                                   uint32_t timeout_ms);
int listen_pcm_stream_player_finish(pcm_stream_player_t *handle);

void listen_pcm_stream_player_stop(pcm_stream_player_t *handle);
void listen_pcm_stream_player_pause(pcm_stream_player_t *handle);
void listen_pcm_stream_player_resume(pcm_stream_player_t *handle);

void listen_pcm_stream_player_add_callback(pcm_stream_player_t *handle,
                                           pcm_stream_player_callback_t *callback);

#endif
