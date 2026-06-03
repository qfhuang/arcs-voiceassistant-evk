#include "wakeup_debug.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "mbedtls/md5.h"
#include "shell.h"
#include "wakeup_service.h"

#define TAG "wakeup_debug"
#include "lisa_log.h"

static volatile bool wakeup_uac_record_flag = false;
static bool s_registered = false;

__attribute__((weak)) int app_usb_audio_write(void *data, uint32_t sample, uint32_t channel, uint8_t bit)
{
    (void)data;
    (void)sample;
    (void)channel;
    (void)bit;
    return -1;
}

__attribute__((weak)) int app_usb_cdc_audio_write(uint8_t *data, uint32_t len)
{
    (void)data;
    (void)len;
    return -1;
}

int app_usb_cdc_audio_prepare_transfer(uint8_t wakeup_sensitivity, bool fan_on)
{
    int ret;

    ret = wakeup_service_stop();
    if (ret != 0) {
        LOGE("wakeup_service_stop before CDC audio transfer failed: %d", ret);
        return ret;
    }

    ret = wakeup_service_sensitivity_set((wakeup_service_sensitivity_level_t)wakeup_sensitivity);
    if (ret != 0) {
        LOGE("wakeup_service_sensitivity_set(%u) before CDC audio transfer failed: %d",
             (unsigned int)wakeup_sensitivity,
             ret);
        return ret;
    }

    ret = wakeup_service_fan_state_set(fan_on);
    if (ret != 0) {
        LOGE("wakeup_service_fan_state_set(%u) before CDC audio transfer failed: %d",
             (unsigned int)fan_on,
             ret);
        return ret;
    }

    ret = wakeup_service_start();
    if (ret != 0) {
        LOGE("wakeup_service_start before CDC audio transfer failed: %d", ret);
        return ret;
    }

    LOGI("wakeup service restarted for CDC audio transfer, sensitivity=%u fan_on=%u",
         (unsigned int)wakeup_sensitivity,
         (unsigned int)fan_on);
    return 0;
}

static mbedtls_md5_context cdc_md5_ctx;
static bool cdc_md5_initialized = false;
static uint64_t cdc_total_bytes = 0;

static void wakeup_debug_stream_output(uint8_t *data, uint32_t len)
{
#define WAKEUP_STREAM_CHANNELS       5
#define WAKEUP_STREAM_SAMPLE_CNT     256
#define WAKEUP_STREAM_ONE_FRAME_SIZE (WAKEUP_STREAM_SAMPLE_CNT * WAKEUP_STREAM_CHANNELS * sizeof(short))

#if CONFIG_APP_USB_AUDIO_ENABLE
    if (wakeup_uac_record_flag) {
        int cnt = len / WAKEUP_STREAM_ONE_FRAME_SIZE;

        for (int i = 0; i < cnt; i++) {
            app_usb_audio_write((char *)data + i * WAKEUP_STREAM_ONE_FRAME_SIZE,
                                WAKEUP_STREAM_SAMPLE_CNT,
                                WAKEUP_STREAM_CHANNELS,
                                16);
        }
    }
#endif

    if (!cdc_md5_initialized) {
        mbedtls_md5_init(&cdc_md5_ctx);
        mbedtls_md5_starts(&cdc_md5_ctx);
        cdc_md5_initialized = true;
        cdc_total_bytes = 0;
    }

    cdc_total_bytes += len;
    mbedtls_md5_update(&cdc_md5_ctx, data, len);
    app_usb_cdc_audio_write(data, len);
}

static struct wakeup_service_raw_stream_node s_raw_stream_node = {
    .cb = wakeup_debug_stream_output,
};

static int shell_wakeup_uac_record(int argc, char **argv)
{
    if (argc < 2) {
        return -1;
    }

    if (strncmp(argv[1], "on", 2) == 0) {
        if (!wakeup_uac_record_flag) {
            wakeup_uac_record_flag = true;
            shellPrint(shellGetCurrent(), "wakeup uac record on success\r\n");
        } else {
            shellPrint(shellGetCurrent(), "wakeup uac record already on\r\n");
        }
    } else if (strncmp(argv[1], "off", 3) == 0) {
        if (wakeup_uac_record_flag) {
            wakeup_uac_record_flag = false;
            shellPrint(shellGetCurrent(), "wakeup uac record off success\r\n");
        } else {
            shellPrint(shellGetCurrent(), "wakeup uac record already off\r\n");
        }
    }

    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 wakeup_uac_record,
                 shell_wakeup_uac_record,
                 "wakeup_uac_record on/off");

int wakeup_debug_init(void)
{
    int ret;

    if (s_registered) {
        return 0;
    }

    ret = wakeup_service_raw_stream_cb_register(&s_raw_stream_node);
    if (ret == 0) {
        s_registered = true;
    }
    return ret;
}

int wakeup_debug_deinit(void)
{
    int ret;

    if (!s_registered) {
        return 0;
    }

    ret = wakeup_service_raw_stream_cb_unregister(&s_raw_stream_node);
    if (ret == 0) {
        s_registered = false;
    }
    return ret;
}
