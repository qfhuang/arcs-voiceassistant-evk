/**
 * @file door_lock_event.c
 * @brief 智能门锁事件分发实现
 */

#include "door_lock_event.h"
#include "pdk_msg.h"

#define TAG "door_lock_evt"
#include "lisa_log.h"

int door_lock_event_publish(uint32_t event, void *data, uint32_t len)
{
    LISA_LOGD(TAG, "publish event: 0x%x, len: %u", event, len);
    return pdk_msg_pub(event, data, len);
}

int door_lock_event_init(void)
{
    LISA_LOGI(TAG, "door lock event init");
    return 0;
}
