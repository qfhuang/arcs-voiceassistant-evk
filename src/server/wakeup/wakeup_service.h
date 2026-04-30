#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "algo_state.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WAKEUP_SERVICE_RESULT_TEXT_MAX_LEN 256
#define WAKEUP_SERVICE_RESULT_WORD_MAX_LEN 64
#define WAKEUP_SERVICE_ANGLE_MAX_CNT 8

typedef enum {
    WAKEUP_SERVICE_EVENT_RESULT = 0,
    WAKEUP_SERVICE_EVENT_TIMEOUT,
    WAKEUP_SERVICE_EVENT_ANGLE,
    WAKEUP_SERVICE_EVENT_STREAM_UPDATE,
    WAKEUP_SERVICE_EVENT_SWITCH_MODE,
} wakeup_service_event_type_t;

typedef enum {
    WAKEUP_SERVICE_SENSITIVITY_LEVEL_0 = 0, /* 极易唤醒 */
    WAKEUP_SERVICE_SENSITIVITY_LEVEL_1,     /* 易唤醒 */
    WAKEUP_SERVICE_SENSITIVITY_LEVEL_2,     /* 默认档位 */
    WAKEUP_SERVICE_SENSITIVITY_LEVEL_3,     /* 难唤醒 */
    WAKEUP_SERVICE_SENSITIVITY_LEVEL_4,     /* 极难唤醒 */
} wakeup_service_sensitivity_level_t;

typedef enum {
    WAKEUP_SERVICE_RES_STORAGE_FLASH = 0,
    WAKEUP_SERVICE_RES_STORAGE_SD = 1,
    WAKEUP_SERVICE_RES_STORAGE_PSRAM = 2,
} wakeup_service_res_storage_t;

typedef struct {
    wakeup_service_res_storage_t storage;
    uintptr_t addr;
    uint32_t size;
} wakeup_service_res_item_t;

typedef struct {
    wakeup_service_res_item_t mlp;
    wakeup_service_res_item_t wrap;
} wakeup_service_resources_t;

typedef struct {
    wakeup_service_event_type_t type;
    char raw_text[WAKEUP_SERVICE_RESULT_TEXT_MAX_LEN];
    char keyword[WAKEUP_SERVICE_RESULT_WORD_MAX_LEN];
    char intent[WAKEUP_SERVICE_RESULT_WORD_MAX_LEN];
    uint16_t resource_id;
    uint16_t ncm;
    int main_keyword;
    int16_t angles[WAKEUP_SERVICE_ANGLE_MAX_CNT];
    uint32_t angle_count;
    int algo_mode; /* valid when type == SWITCH_MODE */
} wakeup_service_result_t;

/**
 * @brief 降噪后音频输出回调类型（单通道提取后）
 */
typedef void (*wakeup_service_audio_out_cb_t)(const void *data, int len);

/**
 * @brief R2M 原始多通道流数据回调类型（用于 debug/CDC 输出）
 */
typedef void (*wakeup_service_raw_stream_cb_t)(uint8_t *data, uint32_t len);

/**
 * @brief 音频输出回调节点（调用者分配，生命周期由调用者管理）
 */
struct wakeup_service_audio_out_node {
    struct wakeup_service_audio_out_node *next;
    wakeup_service_audio_out_cb_t cb;
};

typedef void (*wakeup_service_result_cb_t)(const wakeup_service_result_t *result, void *user_data);

/**
 * @brief 唤醒结果回调节点（调用者分配，生命周期由调用者管理）
 */
struct wakeup_service_result_node {
    struct wakeup_service_result_node *next;
    wakeup_service_result_cb_t cb;
    void *user_data;
};

/**
 * @brief R2M 原始多通道流回调节点（调用者分配，生命周期由调用者管理）
 */
struct wakeup_service_raw_stream_node {
    struct wakeup_service_raw_stream_node *next;
    wakeup_service_raw_stream_cb_t cb;
};

typedef struct {
    const wakeup_service_resources_t *resources;
} wakeup_service_config_t;

int wakeup_service_init(const wakeup_service_config_t *config);
int wakeup_service_start(void);
int wakeup_service_stop(void);
int wakeup_service_deinit(void);
bool wakeup_service_is_running(void);
algo_state_t wakeup_service_get_state(void);

int wakeup_service_sensitivity_set(wakeup_service_sensitivity_level_t level);
wakeup_service_sensitivity_level_t wakeup_service_sensitivity_get(void);

int wakeup_service_result_cb_register(struct wakeup_service_result_node *entry);
int wakeup_service_result_cb_unregister(struct wakeup_service_result_node *entry);

int wakeup_service_audio_out_cb_register(struct wakeup_service_audio_out_node *entry);
int wakeup_service_audio_out_cb_unregister(struct wakeup_service_audio_out_node *entry);

int wakeup_service_raw_stream_cb_register(struct wakeup_service_raw_stream_node *entry);
int wakeup_service_raw_stream_cb_unregister(struct wakeup_service_raw_stream_node *entry);

#ifdef __cplusplus
}
#endif
