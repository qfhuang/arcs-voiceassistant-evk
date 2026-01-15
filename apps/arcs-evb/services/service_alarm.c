#include "service_alarm.h"
#include "alarm.h"
#include "lisa_log.h"
#include "lisa_mem.h"
#include "voice_msg.h"

#include <string.h>

#define TAG "service_alarm"

static uint8_t alarm_init_done = 0;

static void alarm_event_handler(uint64_t timestamp, const uint8_t *text)
{
    struct service_alarm alarm = {0};
    alarm.timestamp = timestamp;
    int cpy_len = strlen(text) > sizeof(alarm.text) - 1 ? sizeof(alarm.text) - 1 : strlen(text);
    memcpy(alarm.text, text, cpy_len);
    LOGI("service alarm, alarm triger, timestamp: %llu", timestamp);
    voice_msg_pub(VOICE_MSG_ALARM_TRIGGER, &alarm, sizeof(struct service_alarm));
}

void service_alarm_init(void)
{
    if (alarm_init_done) {
        return;
    }

    ls_alarm_init(alarm_event_handler);

    alarm_init_done = 1;
}

uint8_t service_alarm_init_done(void)
{
    return alarm_init_done;
}

int service_alarm_add(uint64_t timestamp, const uint8_t *text)
{
    int ret = ls_alarm_insert_by_timestamp(timestamp, text);
    if (ret == 0) {
        LOGI("Alarm added - timestamp: %llu", (unsigned long long)timestamp);
        struct service_alarm alarm = {0};
        alarm.timestamp = timestamp;
        int cpy_len = strlen(text) > sizeof(alarm.text) - 1 ? sizeof(alarm.text) - 1 : strlen(text);
        memcpy(alarm.text, text, cpy_len);
        voice_msg_pub(VOICE_MSG_ALARM_CREATE, &alarm, sizeof(struct service_alarm));
    } else {
        LOGE("Failed to add alarm - timestamp: %llu, ret: %d", (unsigned long long)timestamp, ret);
    }

    return ret;
}

int service_alarm_delete(uint64_t timestamp)
{
    int ret = ls_alarm_delete_by_timestamp(timestamp);
    if (ret == 0) {
        LOGI("Alarm added - timestamp: %llu", (unsigned long long)timestamp);
        struct service_alarm alarm = {0};
        alarm.timestamp = timestamp;
        voice_msg_pub(VOICE_MSG_ALARM_DELETE, &alarm, sizeof(struct service_alarm));
    } else {
        LOGE("Failed to delete alarm - timestamp: %llu, ret: %d", (unsigned long long)timestamp, ret);
    }
    return ret;
}

int service_alarm_get_count(void)
{
    return ls_alarm_count_get();
}

int service_alarm_delete_all(uint32_t cnt)
{
    struct ls_alarm *alarm_node = ls_alarm_get();
    int deleted_count = 0;
    int failed_count = 0;

    // Iterate through all alarms and delete them
    while (alarm_node != NULL) {
        uint64_t timestamp = alarm_node->timestamp;
        // Move to next before deleting current node
        alarm_node = alarm_node->next;

        int ret = ls_alarm_delete_by_timestamp(timestamp);
        if (ret == 0) {
            deleted_count++;
        } else {
            failed_count++;
            LOGE("Failed to delete alarm - timestamp: %llu", (unsigned long long)timestamp);
        }
    }

    if (deleted_count > 0) {
        LOGI("Deleted %d alarm(s)", deleted_count);
    }

    if (failed_count > 0) {
        LOGW("Failed to delete %d alarm(s)", failed_count);
        return -1;
    }

    return 0;
}

struct service_alarm *service_alarm_get_all(uint32_t *cnt)
{
    if (cnt == NULL) {
        return NULL;
    }

    // Get the alarm count
    int alarm_count = ls_alarm_count_get();
    *cnt = alarm_count;

    if (alarm_count == 0) {
        return NULL;
    }

    // Allocate memory for the service_alarm array
    struct service_alarm *alarms = lisa_mem_alloc(sizeof(struct service_alarm) * alarm_count);
    if (alarms == NULL) {
        LOGE("Failed to allocate memory for alarms array");
        *cnt = 0;
        return NULL;
    }

    // Get the alarm linked list head
    struct ls_alarm *alarm_node = ls_alarm_get();

    // Convert linked list to array
    int i = 0;
    while (alarm_node != NULL && i < alarm_count) {
        alarms[i].timestamp = alarm_node->timestamp;
        memset(alarms[i].text, 0, sizeof(alarms[i].text));
        int cpy_len = strlen(alarm_node->text) > sizeof(alarms[i].text) - 1
                      ? sizeof(alarms[i].text) - 1
                      : strlen(alarm_node->text);
        memcpy(alarms[i].text, alarm_node->text, cpy_len);

        alarm_node = alarm_node->next;
        i++;
    }

    return alarms;
}
