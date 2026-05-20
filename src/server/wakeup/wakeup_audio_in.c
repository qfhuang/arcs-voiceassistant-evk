#include "wakeup_audio_in.h"

#include <stdbool.h>
#include <stdint.h>

#include "acomp_wakeup.h"
#include "lisa_audio.h"
#include "lisa_device.h"

#define TAG "wakeup_in"
#include "lisa_log.h"

#if CONFIG_ACMF
#include "acmf.h"
#endif

#define WAKEUP_AUDIO_IN_RECORD_GAIN_ANALOG 36
#define WAKEUP_AUDIO_IN_RECORD_GAIN_DIGITAL 0
#define WAKEUP_AUDIO_IN_PLAY_GAIN_ANALOG 6
#define WAKEUP_AUDIO_IN_PLAY_GAIN_DIGITAL (-20)
#define WAKEUP_AUDIO_IN_DEFAULT_DEVICE_NAME "audio0"
#define WAKEUP_AUDIO_IN_BUFFER_COUNT 12
#define WAKEUP_AUDIO_IN_BUFFER_SAMPLES ACOMP_WAKEUP_AUDIO_INPUT_SAMPLE_CNT


#if defined(CONFIG_ACOMP_WAKEUP_ALGORITHM_TYPE_DUAL_MIC) || \
    defined(CONFIG_SINGLE_WAKEUP_SERVICE_AUDIO_IN_TYPE_DUAL_MIC)
typedef struct {
    short mic0;
    short mic1;
} wakeup_audio_in_mic_t;
#else
typedef struct {
    short mic0;
} wakeup_audio_in_mic_t;
#endif
typedef struct {
    short ref0;
} wakeup_audio_in_ref_t;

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

static const wakeup_audio_in_ref_t g_zero_ref[ACOMP_WAKEUP_AUDIO_INPUT_SAMPLE_CNT] = {0};
static wakeup_audio_in_ctx_t g_wakeup_audio_in = {0};

static lisa_device_t *wakeup_audio_in_dev(wakeup_audio_in_ctx_t *ctx)
{
    return (lisa_device_t *)ctx->audio_dev;
}

static void wakeup_audio_in_dispatch(wakeup_audio_in_ctx_t *ctx,
                                     const wakeup_audio_in_mic_t *mic,
                                     const wakeup_audio_in_ref_t *ref,
                                     uint32_t sample_cnt)
{
    wakeup_audio_in_frame_t frame;

    if (ctx == NULL || ctx->frame_cb == NULL || mic == NULL || sample_cnt == 0) {
        return;
    }

    if (ref == NULL) {
        ref = g_zero_ref;
    }

    frame.mic_data = mic;
    frame.ref_data = ref;
    frame.sample_cnt = sample_cnt;
    ctx->frame_cb(&frame, ctx->frame_cb_user_data);
}

static void wakeup_audio_in_lisa_callback(const lisa_audio_event_t *event, void *user_data)
{
    wakeup_audio_in_ctx_t *ctx = (wakeup_audio_in_ctx_t *)user_data;
    const wakeup_audio_in_ref_t *ref;

    if (ctx == NULL || !ctx->active || event == NULL || event->record_buffer == NULL ||
        event->record_samples == 0) {
        return;
    }

    ref = event->echo_buffer ? (const wakeup_audio_in_ref_t *)event->echo_buffer : g_zero_ref;
    wakeup_audio_in_dispatch(ctx,
                             (const wakeup_audio_in_mic_t *)event->record_buffer,
                             ref,
                             WAKEUP_AUDIO_IN_BUFFER_SAMPLES);
}

#if CONFIG_ACMF
static void wakeup_audio_in_acmf_capture_cb(const acmf_capture_event_t *event, void *user_data)
{
    wakeup_audio_in_ctx_t *ctx = (wakeup_audio_in_ctx_t *)user_data;
    const wakeup_audio_in_ref_t *echo;
    int frames;

    if (ctx == NULL || !ctx->active || event == NULL || event->mic_data == NULL ||
        event->mic_samples == 0) {
        return;
    }

    echo = event->echo_data ? (const wakeup_audio_in_ref_t *)event->echo_data : g_zero_ref;
    frames = event->mic_samples / (sizeof(wakeup_audio_in_mic_t) / sizeof(int16_t));
    if (frames <= 0) {
        return;
    }

    wakeup_audio_in_dispatch(ctx, (const wakeup_audio_in_mic_t *)event->mic_data, echo, (uint32_t)frames);
}
#endif

int wakeup_audio_in_frame_cb_register(wakeup_audio_in_frame_cb_t cb,
                                      void *user_data)
{
    wakeup_audio_in_ctx_t *ctx = &g_wakeup_audio_in;

    if (cb == NULL) {
        return -1;
    }

    if (ctx->frame_cb != NULL && ctx->frame_cb != cb) {
        LOGE("wakeup audio in frame cb already registered");
        return -1;
    }

    ctx->frame_cb = cb;
    ctx->frame_cb_user_data = user_data;
    return 0;
}

int wakeup_audio_in_frame_cb_unregister(wakeup_audio_in_frame_cb_t cb,
                                        void *user_data)
{
    wakeup_audio_in_ctx_t *ctx = &g_wakeup_audio_in;

    if (cb == NULL) {
        return -1;
    }

    if (ctx->frame_cb != cb || ctx->frame_cb_user_data != user_data) {
        return -1;
    }

    ctx->frame_cb = NULL;
    ctx->frame_cb_user_data = NULL;
    return 0;
}

int wakeup_audio_in_start(void)
{
    wakeup_audio_in_ctx_t *ctx = &g_wakeup_audio_in;
    int ret;
    lisa_device_t *audio_dev;
    lisa_audio_record_config_t record_config = {
        .format = {
            .sample_rate = LISA_AUDIO_RATE_16K,
    #if defined(CONFIG_ACOMP_WAKEUP_ALGORITHM_TYPE_DUAL_MIC) || \
        defined(CONFIG_SINGLE_WAKEUP_SERVICE_AUDIO_IN_TYPE_DUAL_MIC)
            .channels = LISA_AUDIO_CH_STEREO,
    #else
        #if CONFIG_LISA_AUDIO_RECORD_MIC0_ENABLE
            .channels = LISA_AUDIO_CH_LEFT,
        #else
            .channels = LISA_AUDIO_CH_RIGHT,
        #endif
    #endif
            .sample_bits = LISA_AUDIO_BIT_16,
        },
        .gain = {
            .analog_gain = WAKEUP_AUDIO_IN_RECORD_GAIN_ANALOG,
            .digital_gain = WAKEUP_AUDIO_IN_RECORD_GAIN_DIGITAL,
        },
        .differential_input = true,
        .enable_hpf = true,
    };
    lisa_audio_play_config_t play_config = {
        .format = {
            .sample_rate = LISA_AUDIO_RATE_16K,
            .channels = LISA_AUDIO_CH_LEFT,
            .sample_bits = LISA_AUDIO_BIT_16,
        },
        .gain = {
            .analog_gain = WAKEUP_AUDIO_IN_PLAY_GAIN_ANALOG,
            .digital_gain = WAKEUP_AUDIO_IN_PLAY_GAIN_DIGITAL,
        },
        .buffer_count = WAKEUP_AUDIO_IN_BUFFER_COUNT,
        .buffer_samples = WAKEUP_AUDIO_IN_BUFFER_SAMPLES,
    };
    lisa_audio_phase_compensation_t phase_comp = {
        .record_skip_samples = 0,
        .echo_skip_samples = 0,
    };

    if (ctx->record_started && ctx->play_started) {
        ctx->active = true;
        return 0;
    }

    if (ctx->audio_dev == NULL) {
        ctx->audio_dev = lisa_device_get(WAKEUP_AUDIO_IN_DEFAULT_DEVICE_NAME);
        if (ctx->audio_dev == NULL) {
            LOGE("Failed to get wakeup audio device");
            return -1;
        }
    }

    audio_dev = wakeup_audio_in_dev(ctx);
    ctx->active = true;

    GPDMA_Initialize();

#if CONFIG_ACMF
    if (!ctx->acmf_registered) {
        acmf_init();
#if CONFIG_ACMF_CARD_ADC
        if (acmf_card_find("adc") == NULL) {
            acmf_card_adc_init();
        }
#endif
#if CONFIG_ACMF_CARD_DAC
        if (acmf_card_find("dac") == NULL) {
            acmf_card_dac_init();
        }
#endif

#if defined(CONFIG_ACOMP_WAKEUP_ALGORITHM_TYPE_DUAL_MIC) || defined(CONFIG_SINGLE_WAKEUP_SERVICE_AUDIO_IN_TYPE_DUAL_MIC)
        acmf_config_t fmt = {.sample_rate = 16000, .channels = 2, .bits_per_sample = 16};
#else
        acmf_config_t fmt = {.sample_rate = 16000, .channels = 1, .bits_per_sample = 16};
#endif
        acmf_handle_t *adc = acmf_handle_open("adc", ACMF_CAP_INPUT, &fmt);
        if (adc == NULL) {
            LOGE("Failed to open ACMF adc handle");
            ctx->active = false;
            return -1;
        }

        ret = acmf_handle_capture_register(adc, wakeup_audio_in_acmf_capture_cb, ctx);
        if (ret != 0) {
            LOGE("Failed to register ACMF capture cb: %d", ret);
            ctx->active = false;
            return ret;
        }
        ctx->acmf_registered = true;
        LOGI("ACMF capture callback registered");
    }
#else
    if (!ctx->callback_registered) {
        ret = lisa_audio_register_callback(audio_dev, wakeup_audio_in_lisa_callback, ctx);
        if (ret != LISA_DEVICE_OK) {
            LOGE("Failed to register wakeup audio callback: %d", ret);
            ctx->active = false;
            return ret;
        }
        ctx->callback_registered = true;
    }
#endif

    ret = lisa_audio_record_config(audio_dev, &record_config);
    if (ret != LISA_DEVICE_OK) {
        LOGE("Failed to configure wakeup record path: %d", ret);
        goto err_unregister;
    }

    ret = lisa_audio_play_config(audio_dev, &play_config);
    if (ret != LISA_DEVICE_OK) {
        LOGE("Failed to configure wakeup play path: %d", ret);
        goto err_unregister;
    }

    ret = lisa_audio_record_start(audio_dev);
    if (ret != LISA_DEVICE_OK) {
        LOGE("Failed to start wakeup record path: %d", ret);
        goto err_unregister;
    }
    ctx->record_started = true;

    ret = lisa_audio_play_start(audio_dev);
    if (ret != LISA_DEVICE_OK) {
        LOGE("Failed to start wakeup play path: %d", ret);
        lisa_audio_record_stop(audio_dev);
        ctx->record_started = false;
        goto err_unregister;
    }
    ctx->play_started = true;

    ret = lisa_audio_set_phase_compensation(audio_dev, &phase_comp);
    if (ret != LISA_DEVICE_OK) {
        LOGW("Failed to set wakeup phase compensation: %d", ret);
    }

    return 0;

err_unregister:
    if (ctx->callback_registered) {
        lisa_audio_unregister_callback(audio_dev, wakeup_audio_in_lisa_callback);
        ctx->callback_registered = false;
    }
    ctx->active = false;
    return ret;
}

void wakeup_audio_in_stop(void)
{
    wakeup_audio_in_ctx_t *ctx = &g_wakeup_audio_in;
    lisa_device_t *audio_dev;

    ctx->active = false;
    if (ctx->audio_dev == NULL) {
        return;
    }

    audio_dev = wakeup_audio_in_dev(ctx);

    if (ctx->callback_registered) {
        (void)lisa_audio_unregister_callback(audio_dev, wakeup_audio_in_lisa_callback);
        ctx->callback_registered = false;
    }

    if (ctx->play_started) {
        (void)lisa_audio_play_stop(audio_dev);
        ctx->play_started = false;
    }

    if (ctx->record_started) {
        (void)lisa_audio_record_stop(audio_dev);
        ctx->record_started = false;
    }
}
