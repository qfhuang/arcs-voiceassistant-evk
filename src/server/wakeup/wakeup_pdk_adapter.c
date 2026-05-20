#include "wakeup_pdk_adapter.h"

#include <stdbool.h>
#include <string.h>

#include "pdk_msg.h"
#include "wakeup_service.h"

#define TAG "wakeup_pdk"
#include "lisa_log.h"

static bool s_registered = false;
static int s_prev_mode = -1;

__attribute__((weak)) bool is_wakeup_keyword(char *keyword)
{
    (void)keyword;
    return false;
}

static bool wakeup_pdk_adapter_is_digit(char c)
{
    return c >= '0' && c <= '9';
}

static bool wakeup_pdk_adapter_is_special(char c)
{
    return c == '\r';
}

static void wakeup_pdk_adapter_normalize_keyword(char *input)
{
    char *dest = input;
    char *src = input;

    if (input == NULL) {
        return;
    }

    while (*src != '\0') {
        if (wakeup_pdk_adapter_is_digit(*src) || wakeup_pdk_adapter_is_special(*src)) {
            src++;
            continue;
        }
        *dest++ = *src++;
    }
    *dest = '\0';
}

static void wakeup_pdk_adapter_result_cb(const wakeup_service_result_t *result, void *user_data)
{
    char keyword[WAKEUP_SERVICE_RESULT_WORD_MAX_LEN] = {0};

    (void)user_data;

    if (result == NULL) {
        return;
    }

#if CONFIG_CATEGORY_EBIKE
    if (result->type == WAKEUP_SERVICE_EVENT_RESULT || result->type == WAKEUP_SERVICE_EVENT_SWITCH_MODE) {
        LOGI("ignore wakeup service event: %d", result->type);
        return;
    }
#endif

    switch (result->type) {
    case WAKEUP_SERVICE_EVENT_RESULT:
        // LOGI("wakeup result: %s", result->raw_text);
        if (result->intent[0] != '\0') {
            strncpy(keyword, result->intent, sizeof(keyword) - 1U);
            wakeup_pdk_adapter_normalize_keyword(keyword);
        } else if (result->keyword[0] != '\0') {
            strncpy(keyword, result->keyword, sizeof(keyword) - 1U);
        }

        if (keyword[0] == '\0') {
            return;
        }

        if (is_wakeup_keyword(keyword)) {
            pdk_msg_pub(PDK_MSG_WAKEUP_KEYWORD, keyword, strlen(keyword) + 1U);
        } else {
            pdk_msg_pub(PDK_MSG_WAKEUP_COMMAND, keyword, strlen(keyword) + 1U);
        }
        return;

    case WAKEUP_SERVICE_EVENT_TIMEOUT:
        LOGI("wakeup timeout");
        return;

    case WAKEUP_SERVICE_EVENT_ANGLE:
        for (uint32_t i = 0; i < result->angle_count; i++) {
            LOGD("wakeup angle[%u]: %d", i, result->angles[i]);
        }
        return;

    case WAKEUP_SERVICE_EVENT_SWITCH_MODE:
        if (result->algo_mode == s_prev_mode) {
            return;
        }

        if (result->algo_mode == 0) {
            pdk_msg_pub(PDK_MSG_WAKEUP_RECOGNIZED_FINISH, NULL, 0);
        } else {
            pdk_msg_pub(PDK_MSG_WAKEUP_RECOGNIZED_START, NULL, 0);
        }
        LOGI("wakeup switch mode to: %d", result->algo_mode);
        s_prev_mode = result->algo_mode;
        return;

    case WAKEUP_SERVICE_EVENT_STREAM_UPDATE:
    default:
        return;
    }
}

static struct wakeup_service_result_node s_result_node = {
    .cb = wakeup_pdk_adapter_result_cb,
    .user_data = NULL,
};

int wakeup_pdk_adapter_init(void)
{
    int ret;

    if (s_registered) {
        return 0;
    }

    s_prev_mode = -1;
    ret = wakeup_service_result_cb_register(&s_result_node);
    if (ret == 0) {
        s_registered = true;
    }
    return ret;
}

int wakeup_pdk_adapter_deinit(void)
{
    int ret;

    if (!s_registered) {
        return 0;
    }

    ret = wakeup_service_result_cb_unregister(&s_result_node);
    if (ret == 0) {
        s_registered = false;
        s_prev_mode = -1;
    }
    return ret;
}
