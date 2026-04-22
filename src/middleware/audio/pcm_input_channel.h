#ifndef __PCM_INPUT_CHANNEL_H__
#define __PCM_INPUT_CHANNEL_H__

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    PCM_INPUT_CHANNEL_STATE_CLOSED = 0,
    PCM_INPUT_CHANNEL_STATE_OPEN,
    PCM_INPUT_CHANNEL_STATE_STARTED,
    PCM_INPUT_CHANNEL_STATE_STOPPED,
} pcm_input_channel_state_e;

typedef struct {
    uint32_t sample_rate;
    uint8_t channels;
    uint8_t bits_per_sample;
} pcm_input_format_t;

typedef struct {
    const uint8_t *data;
    uint32_t size;
} pcm_input_frame_t;

struct pcm_input_channel_s;
typedef struct pcm_input_channel_s pcm_input_channel_t;

typedef struct {
    int (*open)(pcm_input_channel_t *channel);
    int (*start)(pcm_input_channel_t *channel);
    int (*read_frame)(pcm_input_channel_t *channel, pcm_input_frame_t *frame, uint32_t timeout_ms);
    int (*pause)(pcm_input_channel_t *channel);
    int (*resume)(pcm_input_channel_t *channel);
    int (*stop)(pcm_input_channel_t *channel);
    void (*close)(pcm_input_channel_t *channel);
    int (*get_format)(pcm_input_channel_t *channel, pcm_input_format_t *format);
    void (*destroy)(pcm_input_channel_t *channel);
} pcm_input_channel_ops_t;

struct pcm_input_channel_s {
    const char *name;
    const pcm_input_channel_ops_t *ops;
    pcm_input_channel_state_e state;
};

static inline int pcm_input_channel_open(pcm_input_channel_t *channel)
{
    if (channel == NULL || channel->ops == NULL || channel->ops->open == NULL) {
        return -1;
    }

    return channel->ops->open(channel);
}

static inline int pcm_input_channel_start(pcm_input_channel_t *channel)
{
    if (channel == NULL || channel->ops == NULL || channel->ops->start == NULL) {
        return -1;
    }

    return channel->ops->start(channel);
}

static inline int pcm_input_channel_read_frame(pcm_input_channel_t *channel,
                                               pcm_input_frame_t *frame,
                                               uint32_t timeout_ms)
{
    if (channel == NULL || channel->ops == NULL || channel->ops->read_frame == NULL) {
        return -1;
    }

    return channel->ops->read_frame(channel, frame, timeout_ms);
}

static inline int pcm_input_channel_pause(pcm_input_channel_t *channel)
{
    if (channel == NULL || channel->ops == NULL || channel->ops->pause == NULL) {
        return -1;
    }

    return channel->ops->pause(channel);
}

static inline int pcm_input_channel_resume(pcm_input_channel_t *channel)
{
    if (channel == NULL || channel->ops == NULL || channel->ops->resume == NULL) {
        return -1;
    }

    return channel->ops->resume(channel);
}

static inline int pcm_input_channel_stop(pcm_input_channel_t *channel)
{
    if (channel == NULL || channel->ops == NULL || channel->ops->stop == NULL) {
        return -1;
    }

    return channel->ops->stop(channel);
}

static inline void pcm_input_channel_close(pcm_input_channel_t *channel)
{
    if (channel != NULL && channel->ops != NULL && channel->ops->close != NULL) {
        channel->ops->close(channel);
    }
}

static inline int pcm_input_channel_get_format(pcm_input_channel_t *channel, pcm_input_format_t *format)
{
    if (channel == NULL || channel->ops == NULL || channel->ops->get_format == NULL) {
        return -1;
    }

    return channel->ops->get_format(channel, format);
}

static inline void pcm_input_channel_destroy(pcm_input_channel_t *channel)
{
    if (channel != NULL && channel->ops != NULL && channel->ops->destroy != NULL) {
        channel->ops->destroy(channel);
    }
}

#endif
