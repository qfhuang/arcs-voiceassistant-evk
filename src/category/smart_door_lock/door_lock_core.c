/**
 * @file door_lock_core.c
 * @brief 智能门锁核心调度实现
 *
 * 事件驱动的业务流程调度：
 * 1. 订阅门锁事件
 * 2. 收到事件后在独立任务中执行对应流程
 * 3. 流程完成后发布结果事件
 */

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"

#include "door_lock_core.h"
#include "door_lock_event.h"
#include "camera_mgr.h"
#include "algo_mgr.h"
#include "display_mgr.h"
#include "cloud_stream_mgr.h"
#include "pdk_msg.h"

#define TAG "door_lock_core"
#include "lisa_log.h"

#define CORE_TASK_STACK_SIZE    (8 * 1024)
#define CORE_TASK_PRIORITY      5
#define CORE_QUEUE_LEN          8
#define FRAME_TIMEOUT_MS        1000
#define DISPLAY_IDLE_TIMEOUT_MS 5000  /* 猫眼预览无操作超时 */
#define DISPLAY_STATS_INTERVAL_MS 1000
#define RTSP_SESSION_TIMEOUT_MS 30000
#define RTSP_TIMER_TASK_STACK   (2 * 1024)
#define RTSP_TIMER_TASK_PRIO    (CORE_TASK_PRIORITY - 1)

/**
 * @brief 内部命令消息
 */
struct core_cmd {
    uint32_t event;
    uint8_t data[32];
    uint32_t data_len;
};

static QueueHandle_t s_cmd_queue;
static TaskHandle_t s_core_task;
static TaskHandle_t s_rtsp_timer_task;
static volatile uint8_t s_rtsp_timeout_stop_pending;

/* ---- 业务流程（桩实现，后续补充具体逻辑） ---- */

static void handle_face_detect(void)
{
    LISA_LOGI(TAG, "=== face detect flow start ===");

    /* 1. 开启 IR 摄像头 */
    if (camera_mgr_init(CAMERA_TYPE_IR) != 0) {
        LISA_LOGE(TAG, "failed to init IR camera");
        return;
    }
    if (camera_mgr_start(CAMERA_TYPE_IR) != 0) {
        LISA_LOGE(TAG, "failed to start IR camera");
        return;
    }

    /* 2. 获取一帧 IR 数据 */
    struct camera_frame frame;
    if (camera_mgr_get_frame(CAMERA_TYPE_IR, &frame, FRAME_TIMEOUT_MS) != 0) {
        LISA_LOGE(TAG, "failed to get IR frame");
        camera_mgr_stop(CAMERA_TYPE_IR);
        return;
    }

    /* 3. 执行人脸检测 */
    struct door_lock_face_result face_result = {0};
    algo_mgr_face_detect(frame.data, frame.size, frame.width, frame.height, &face_result);
    door_lock_event_publish(DOOR_LOCK_EVT_FACE_RESULT, &face_result, sizeof(face_result));

    /* 4. 执行活体检测 */
    struct door_lock_liveness_result liveness_result = {0};
    algo_mgr_liveness_detect(frame.data, frame.size, frame.width, frame.height, &liveness_result);
    door_lock_event_publish(DOOR_LOCK_EVT_LIVENESS_RESULT, &liveness_result, sizeof(liveness_result));

    /* 5. 释放帧数据并停止 */
    camera_mgr_release_frame(CAMERA_TYPE_IR, &frame);
    camera_mgr_stop(CAMERA_TYPE_IR);

    LISA_LOGI(TAG, "=== face detect flow end, face=%d liveness=%d ===",
              face_result.detected, liveness_result.is_live);
}

static volatile int s_display_running;  /* display 流程运行标志 */

static void handle_display(void)
{
    LISA_LOGI(TAG, "=== display flow start ===");

    /* 1. 初始化显示 */
    display_mgr_init();

    /* 2. 开启 RGB 摄像头 */
    if (camera_mgr_init(CAMERA_TYPE_RGB) != 0) {
        LISA_LOGE(TAG, "failed to init RGB camera");
        return;
    }
    if (camera_mgr_start(CAMERA_TYPE_RGB) != 0) {
        LISA_LOGE(TAG, "failed to start RGB camera");
        return;
    }

    /* 3. 持续获取帧并上屏，直到超时或收到停止事件 */
    s_display_running = 1;
    TickType_t last_activity = xTaskGetTickCount();
    TickType_t stats_start = last_activity;
    uint32_t frame_ok = 0;
    uint32_t capture_fail = 0;
    uint32_t display_fail = 0;
    uint32_t last_width = 0;
    uint32_t last_height = 0;
    uint32_t last_size = 0;
    uint32_t last_format = 0;

    while (s_display_running) {
        struct camera_frame frame;
        int cap_ret = camera_mgr_get_frame(CAMERA_TYPE_RGB, &frame, FRAME_TIMEOUT_MS);
        if (cap_ret == 0) {
            last_width = frame.width;
            last_height = frame.height;
            last_size = frame.size;
            last_format = frame.format;

            int disp_ret = display_mgr_show_frame(frame.data, frame.size,
                                                  frame.width, frame.height, frame.format);
            if (disp_ret == 0) {
                frame_ok++;
            } else {
                display_fail++;
                LISA_LOGW(TAG, "[disp] display failed: %d", disp_ret);
            }
            camera_mgr_release_frame(CAMERA_TYPE_RGB, &frame);
        } else {
            capture_fail++;
            LISA_LOGW(TAG, "[disp] capture failed: %d", cap_ret);
        }

        TickType_t now = xTaskGetTickCount();
        if ((now - stats_start) >= pdMS_TO_TICKS(DISPLAY_STATS_INTERVAL_MS)) {
            LISA_LOGI(TAG, "[disp] ok=%u cap_fail=%u lcd_fail=%u last=%ux%u %uB fmt=%u",
                      frame_ok, capture_fail, display_fail,
                      last_width, last_height, last_size, last_format);
            frame_ok = 0;
            capture_fail = 0;
            display_fail = 0;
            stats_start = now;
        }

        /* 检查队列中是否有停止命令（非阻塞） */
        struct core_cmd peek_cmd;
        if (xQueuePeek(s_cmd_queue, &peek_cmd, 0) == pdTRUE) {
            /* 有新命令，退出循环让主循环处理 */
            break;
        }

        /* 检查无操作超时 */
        if ((now - last_activity) >= pdMS_TO_TICKS(DISPLAY_IDLE_TIMEOUT_MS)) {
            LISA_LOGI(TAG, "display idle timeout (%d ms), auto stop", DISPLAY_IDLE_TIMEOUT_MS);
            break;
        }
    }

    /* 4. 清屏并停止摄像头 */
    s_display_running = 0;
    display_mgr_clear();
    camera_mgr_stop(CAMERA_TYPE_RGB);

    LISA_LOGI(TAG, "=== display flow end ===");
}

static void handle_stop_display(void)
{
    LISA_LOGI(TAG, "stopping display flow");
    s_display_running = 0;
}

static void handle_cloud_stream(void)
{
    LISA_LOGI(TAG, "=== cloud stream flow start ===");

    /* 1. 开启 RGB 摄像头 */
    if (camera_mgr_init(CAMERA_TYPE_RGB) != 0) {
        LISA_LOGE(TAG, "failed to init RGB camera");
        return;
    }
    if (camera_mgr_start(CAMERA_TYPE_RGB) != 0) {
        LISA_LOGE(TAG, "failed to start RGB camera");
        return;
    }

    /* 2. 连接云端 */
    if (cloud_stream_mgr_connect() != 0) {
        LISA_LOGE(TAG, "failed to connect cloud");
        camera_mgr_stop(CAMERA_TYPE_RGB);
        return;
    }

    /* 3. 获取帧并推流（当前为单帧演示） */
    /* TODO: 实现持续帧发送循环 */
    struct camera_frame frame;
    if (camera_mgr_get_frame(CAMERA_TYPE_RGB, &frame, FRAME_TIMEOUT_MS) == 0) {
        cloud_stream_mgr_send_frame(frame.data, frame.size,
                                    frame.width, frame.height, frame.format);
        camera_mgr_release_frame(CAMERA_TYPE_RGB, &frame);
    }

    LISA_LOGI(TAG, "=== cloud stream flow end ===");
}

static void handle_stop_cloud_stream(void)
{
    LISA_LOGI(TAG, "stopping cloud stream flow");
    cloud_stream_mgr_disconnect();
    camera_mgr_stop(CAMERA_TYPE_RGB);
}

static void ensure_display_preview_released(void)
{
    /* 收敛 RTSP 前的本地预览释放路径，避免与 RGB 资源争用。 */
    handle_stop_display();
    display_mgr_clear();
    display_mgr_deinit();
    camera_mgr_stop(CAMERA_TYPE_RGB);
}

static void rtsp_session_timer_task(void *param)
{
    TaskHandle_t self;
    uint32_t notified;

    (void)param;
    self = xTaskGetCurrentTaskHandle();
    notified = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(RTSP_SESSION_TIMEOUT_MS));
    if (notified == 0) {
        LISA_LOGI(TAG, "rtsp session timeout (%d ms), auto stop", RTSP_SESSION_TIMEOUT_MS);
        s_rtsp_timeout_stop_pending = 1;
        door_lock_event_publish(DOOR_LOCK_EVT_STOP_RTSP_STREAM, NULL, 0);
    }
    if (s_rtsp_timer_task == self) {
        s_rtsp_timer_task = NULL;
    }
    vTaskDelete(NULL);
}

static void rtsp_cleanup(const char *reason)
{
    TaskHandle_t timer_task = s_rtsp_timer_task;

    if (timer_task != NULL) {
        /* 先摘除全局句柄，再通知旧 task，避免新会话句柄被旧 task 覆盖。 */
        s_rtsp_timer_task = NULL;
        xTaskNotifyGive(timer_task);
    }

    if (cloud_stream_mgr_get_state() == CLOUD_STREAM_STATE_IDLE) {
        LISA_LOGI(TAG, "rtsp session stop (%s): already idle", reason);
        return;
    }

    LISA_LOGI(TAG, "rtsp session stop (%s): cleanup", reason);
    cloud_stream_mgr_disconnect();
}

static void handle_rtsp_stream(void)
{
    enum cloud_stream_state state = cloud_stream_mgr_get_state();

    LISA_LOGI(TAG, "rtsp session start request");
    if (state != CLOUD_STREAM_STATE_IDLE) {
        LISA_LOGW(TAG, "rtsp start ignored, state=%d", state);
        return;
    }

    /* RTSP 与本地 display 预览互斥：启动前释放本地预览资源。 */
    ensure_display_preview_released();

    if (cloud_stream_mgr_connect() != 0) {
        LISA_LOGE(TAG, "failed to start rtsp stream backend");
        rtsp_cleanup("error_connect");
        return;
    }

    if (s_rtsp_timer_task == NULL) {
        if (xTaskCreate(rtsp_session_timer_task, "dl_rtsp_t", RTSP_TIMER_TASK_STACK, NULL,
                        RTSP_TIMER_TASK_PRIO, &s_rtsp_timer_task) != pdPASS) {
            LISA_LOGE(TAG, "failed to create rtsp timer task");
            rtsp_cleanup("error_timer");
            return;
        }
    }

    LISA_LOGI(TAG, "rtsp stream started, timeout=%d ms", RTSP_SESSION_TIMEOUT_MS);
}

static void handle_stop_rtsp_stream(void)
{
    const char *reason = s_rtsp_timeout_stop_pending ? "timeout" : "manual";
    s_rtsp_timeout_stop_pending = 0;

    rtsp_cleanup(reason);
}

/* ---- 核心任务 ---- */

static void core_task(void *param)
{
    struct core_cmd cmd;

    LISA_LOGI(TAG, "core task started");

    while (1) {
        if (xQueueReceive(s_cmd_queue, &cmd, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        LISA_LOGD(TAG, "processing event: 0x%x", cmd.event);

        switch (cmd.event) {
        case DOOR_LOCK_EVT_FACE_DETECT:
            handle_face_detect();
            break;
        case DOOR_LOCK_EVT_DISPLAY:
            handle_display();
            break;
        case DOOR_LOCK_EVT_STOP_DISPLAY:
            handle_stop_display();
            break;
        case DOOR_LOCK_EVT_CLOUD_STREAM:
            handle_cloud_stream();
            break;
        case DOOR_LOCK_EVT_STOP_CLOUD_STREAM:
            handle_stop_cloud_stream();
            break;
        case DOOR_LOCK_EVT_RTSP_STREAM:
            handle_rtsp_stream();
            break;
        case DOOR_LOCK_EVT_STOP_RTSP_STREAM:
            handle_stop_rtsp_stream();
            break;
        default:
            LISA_LOGW(TAG, "unknown event: 0x%x", cmd.event);
            break;
        }
    }
}

/* ---- pdk_msg 事件回调 ---- */

static void on_door_lock_event(void *unused, uint32_t msg_id, void *data, uint32_t len,
                               void *user_data)
{
    struct core_cmd cmd = {0};
    cmd.event = msg_id;
    if (data && len > 0 && len <= sizeof(cmd.data)) {
        memcpy(cmd.data, data, len);
        cmd.data_len = len;
    }

    if (xQueueSend(s_cmd_queue, &cmd, pdMS_TO_TICKS(100)) != pdTRUE) {
        LISA_LOGW(TAG, "cmd queue full, drop event 0x%x", msg_id);
    }
}

int door_lock_core_init(void)
{
    LISA_LOGI(TAG, "door lock core init");

    /* 创建命令队列 */
    s_cmd_queue = xQueueCreate(CORE_QUEUE_LEN, sizeof(struct core_cmd));
    if (!s_cmd_queue) {
        LISA_LOGE(TAG, "failed to create cmd queue");
        return -1;
    }

    /* 创建核心任务 */
    if (xTaskCreate(core_task, "dl_core", CORE_TASK_STACK_SIZE, NULL,
                    CORE_TASK_PRIORITY, &s_core_task) != pdPASS) {
        LISA_LOGE(TAG, "failed to create core task");
        return -1;
    }

    /* 订阅门锁事件 */
    pdk_msg_sub(DOOR_LOCK_EVT_FACE_DETECT, on_door_lock_event, NULL);
    pdk_msg_sub(DOOR_LOCK_EVT_DISPLAY, on_door_lock_event, NULL);
    pdk_msg_sub(DOOR_LOCK_EVT_STOP_DISPLAY, on_door_lock_event, NULL);
    pdk_msg_sub(DOOR_LOCK_EVT_CLOUD_STREAM, on_door_lock_event, NULL);
    pdk_msg_sub(DOOR_LOCK_EVT_STOP_CLOUD_STREAM, on_door_lock_event, NULL);
    pdk_msg_sub(DOOR_LOCK_EVT_RTSP_STREAM, on_door_lock_event, NULL);
    pdk_msg_sub(DOOR_LOCK_EVT_STOP_RTSP_STREAM, on_door_lock_event, NULL);

    return 0;
}
