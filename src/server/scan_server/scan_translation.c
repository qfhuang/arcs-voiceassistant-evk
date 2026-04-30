#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"

#include "translation/acomp_translation.h"

#define TAG "scan_trans"
#include "lisa_log.h"

/* Translation types */
#define TRANS_TYPE_CN2EN        1
#define TRANS_TYPE_EN2CN        2

/* Translation status */
#define TRANS_STATUS_BEGIN      (1UL << 0)
#define TRANS_STATUS_END        (1UL << 2)

/* Module state */
static struct {
    SemaphoreHandle_t trans_done_sem;
    char trans_result[512];
    bool trans_result_ready;
    bool trans_seen_begin;
    bool trans_seen_end;
} g_scan_trans;

/* Forward declarations */
int scan_translation_init(void);
const char *scan_translation_get_result(void);
void scan_translation_cleanup(void);

/* Translation event callback */

static void translation_try_finish(void)
{
    if (g_scan_trans.trans_done_sem &&
        g_scan_trans.trans_seen_begin &&
        g_scan_trans.trans_seen_end ) {
        xSemaphoreGive(g_scan_trans.trans_done_sem);
    }
}

static void translation_event_handler(uint32_t event, void *event_data,
                                       uint32_t event_data_len, void *priv)
{
    (void)priv;

    if ((event & TRANS_CB_EVENT_RESULT) &&
        event_data && event_data_len > 0) {
        if (!g_scan_trans.trans_seen_begin) {
            return;
        }

        uint32_t copy_len = event_data_len;
        if (copy_len >= sizeof(g_scan_trans.trans_result)) {
            copy_len = sizeof(g_scan_trans.trans_result) - 1;
        }

        memcpy(g_scan_trans.trans_result, event_data, copy_len);
        g_scan_trans.trans_result[copy_len] = '\0';

        LISA_LOGI(TAG, "translation result: %s", g_scan_trans.trans_result);

        if (g_scan_trans.trans_result[0] != '\0') {
            g_scan_trans.trans_result_ready = true;
        }

        translation_try_finish();
    }

    if ((event & TRANS_CB_EVENT_STATUS) &&
        event_data && event_data_len >= sizeof(uint32_t)) {
        uint32_t status = *(uint32_t *)event_data;
        LISA_LOGI(TAG, "translation status: %u", status);

        if (status == TRANS_STATUS_BEGIN) {
            g_scan_trans.trans_seen_begin = true;
            g_scan_trans.trans_seen_end = false;
            g_scan_trans.trans_result_ready = false;
            memset(g_scan_trans.trans_result, 0,
                   sizeof(g_scan_trans.trans_result));
        } else if (status == TRANS_STATUS_END) {
            g_scan_trans.trans_seen_end = true;
        }

        translation_try_finish();
    }
}

/* Public API */

int scan_translation_init(void)
{
    memset(&g_scan_trans, 0, sizeof(g_scan_trans));

    g_scan_trans.trans_done_sem = xSemaphoreCreateBinary();
    if (!g_scan_trans.trans_done_sem) {
        LISA_LOGE(TAG, "create trans_done_sem failed");
        return -1;
    }

    int ret = acomp_translation_do_prepare(translation_event_handler, NULL);
    if (ret != 0) {
        LISA_LOGE(TAG, "acomp_translation_do_prepare failed: %d", ret);
        vSemaphoreDelete(g_scan_trans.trans_done_sem);
        return ret;
    }

    LISA_LOGI(TAG, "scan_translation_init ok");
    return 0;
}

int scan_translation_translate(const char *text, uint8_t language)
{
    /* Set translation direction based on source language */
    int type = (language == 0) ? TRANS_TYPE_CN2EN : TRANS_TYPE_EN2CN;

    if (!text || strlen(text) == 0) {
        LISA_LOGE(TAG, "invalid text");
        return -1;
    }

    LISA_LOGI(TAG, "Translation direction: %s",
              (language == 0) ? "Chinese->English" : "English->Chinese");

    g_scan_trans.trans_seen_begin = false;
    g_scan_trans.trans_seen_end = false;
    g_scan_trans.trans_result_ready = false;
    memset(g_scan_trans.trans_result, 0, sizeof(g_scan_trans.trans_result));
    xSemaphoreTake(g_scan_trans.trans_done_sem, 0);

    int ret = acomp_translation_set_res_type(type);
    if (ret != 0) {
        LISA_LOGE(TAG, "acomp_translation_set_res_type failed: %d", ret);
        return ret;
    }

    ret = acomp_translation_translate(text, strlen(text));
    if (ret != 0) {
        LISA_LOGE(TAG, "acomp_translation_translate failed: %d", ret);
        return ret;
    }

    /* Wait for translation to complete */
    if (xSemaphoreTake(g_scan_trans.trans_done_sem,
                       pdMS_TO_TICKS(10000)) != pdPASS) {
        LISA_LOGE(TAG, "translation timeout");
        return -1;
    }

    LISA_LOGI(TAG, "translation completed");
    return 0;
}

const char *scan_translation_get_result(void)
{
    return g_scan_trans.trans_result_ready ? g_scan_trans.trans_result : NULL;
}

void scan_translation_cleanup(void)
{
    acomp_translation_do_cleanup();

    if (g_scan_trans.trans_done_sem) {
        vSemaphoreDelete(g_scan_trans.trans_done_sem);
        g_scan_trans.trans_done_sem = NULL;
    }

    LISA_LOGI(TAG, "scan_translation_cleanup ok");
}
