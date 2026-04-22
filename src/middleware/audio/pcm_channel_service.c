#define TAG "pcm_channel_service"

#include "pcm_channel_service.h"
#include <stdbool.h>
#include "lisa_log.h"
#include "player_mgr.h"

typedef struct {
    pcm_channel_bridge_t *bridge;
    pcm_input_channel_t *channel;
    bool initialized;
    bool started;
} pcm_channel_service_t;

static pcm_channel_service_t s_pcm_channel_service = {0};

__attribute__((weak)) int pcm_channel_service_get_default_flash_config(pcm_flash_channel_config_t *config)
{
    if (config == NULL) {
        return -1;
    }

    /*
     * Flash-backed validation is optional. Keep zero defaults invalid so the
     * application layer can either override them or pass runtime arguments.
     */
    pcm_flash_channel_fill_default_config(config);
    if (config->flash_addr == 0U || config->data_size == 0U) {
        return -1;
    }

    return 0;
}

int pcm_channel_service_init(void)
{
    if (s_pcm_channel_service.initialized) {
        return 0;
    }

    s_pcm_channel_service.bridge = pcm_channel_bridge_create(PCM_STREAM);
    if (s_pcm_channel_service.bridge == NULL) {
        return -1;
    }

    s_pcm_channel_service.initialized = true;
    return 0;
}

int pcm_channel_service_start_channel(pcm_input_channel_t *channel,
                                      pcm_channel_bridge_stereo_policy_e stereo_policy,
                                      uint32_t read_timeout_ms,
                                      pcm_channel_bridge_event_cb_t cb,
                                      void *arg)
{
    pcm_channel_bridge_start_config_t bridge_config;
    int ret;

    if (channel == NULL) {
        return -1;
    }

    ret = pcm_channel_service_init();
    if (ret != 0) {
        pcm_input_channel_destroy(channel);
        return ret;
    }

    if (s_pcm_channel_service.started) {
        pcm_input_channel_destroy(channel);
        return -1;
    }

    s_pcm_channel_service.channel = channel;
    bridge_config.channel = channel;
    bridge_config.stereo_policy = stereo_policy;
    bridge_config.read_timeout_ms = read_timeout_ms;

    ret = pcm_channel_bridge_start(s_pcm_channel_service.bridge, &bridge_config, cb, arg);
    if (ret != 0) {
        pcm_input_channel_destroy(s_pcm_channel_service.channel);
        s_pcm_channel_service.channel = NULL;
        return ret;
    }

    s_pcm_channel_service.started = true;
    return 0;
}

int pcm_channel_service_start_default_flash(pcm_channel_bridge_event_cb_t cb, void *arg)
{
    pcm_flash_channel_config_t config;
    int ret;

    ret = pcm_channel_service_get_default_flash_config(&config);
    if (ret != 0) {
        LISA_LOGW(TAG, "default flash PCM config is not provided by application");
        return ret;
    }

    return pcm_channel_service_start_flash(&config, cb, arg);
}

int pcm_channel_service_start_flash(const pcm_flash_channel_config_t *config,
                                    pcm_channel_bridge_event_cb_t cb,
                                    void *arg)
{
    pcm_input_channel_t *channel;
    pcm_channel_bridge_stereo_policy_e stereo_policy = PCM_CHANNEL_BRIDGE_STEREO_LEFT;

    if (config == NULL) {
        return -1;
    }

    channel = pcm_flash_channel_create(config);
    if (channel == NULL) {
        return -1;
    }

    if (config->channels == 2U) {
        stereo_policy = PCM_CHANNEL_BRIDGE_STEREO_MIX;
    }

    return pcm_channel_service_start_channel(channel, stereo_policy, 100, cb, arg);
}

int pcm_channel_service_stop(void)
{
    if (!s_pcm_channel_service.initialized) {
        return 0;
    }

    if (s_pcm_channel_service.started) {
        (void)pcm_channel_bridge_stop(s_pcm_channel_service.bridge);
        s_pcm_channel_service.started = false;
    }

    if (s_pcm_channel_service.channel != NULL) {
        pcm_input_channel_destroy(s_pcm_channel_service.channel);
        s_pcm_channel_service.channel = NULL;
    }

    return 0;
}

int pcm_channel_service_pause(void)
{
    if (!s_pcm_channel_service.initialized || !s_pcm_channel_service.started ||
        s_pcm_channel_service.bridge == NULL) {
        return 0;
    }

    return pcm_channel_bridge_pause(s_pcm_channel_service.bridge);
}

int pcm_channel_service_resume(void)
{
    if (!s_pcm_channel_service.initialized || !s_pcm_channel_service.started ||
        s_pcm_channel_service.bridge == NULL) {
        return 0;
    }

    return pcm_channel_bridge_resume(s_pcm_channel_service.bridge);
}
