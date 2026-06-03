#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "acomp_palm.h"
#include "algo_state.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int x;
    int y;
    int w;
    int h;
} palm_service_rect_t;

typedef struct {
    int x;
    int y;
    float score;
    float visable;
} palm_service_align_point_t;

typedef struct {
    uint32_t results_count;
    bool has_palm;
    uint32_t max_palm_index;
    palm_service_rect_t palm_rect;
    float palm_score;
    int align_point_count;
    palm_service_align_point_t align_points[ACOMP_PALM_MAX_ALIGN_CNT];
    int palm_id;
    int feature_count;
    float features[ACOMP_PALM_MAX_FEATURE_CNT];
    int compare_count;
    float compare_scores[ACOMP_PALM_MAX_RESULT_CNT];
} palm_service_result_t;

typedef struct {
    const uint8_t *data;
    uint32_t index;
    uint32_t length;
    uint16_t width;
    uint16_t height;
    acomp_palm_pixel_format_t format;
} palm_service_frame_t;

typedef enum {
    PALM_SERVICE_RES_STORAGE_FLASH = 0,
    PALM_SERVICE_RES_STORAGE_SD = 1,
    PALM_SERVICE_RES_STORAGE_PSRAM = 2,
} palm_service_res_storage_t;

typedef struct {
    palm_service_res_storage_t storage;
    uintptr_t addr;
    uint32_t size;
} palm_service_res_item_t;

typedef struct {
    palm_service_res_item_t detect;
    palm_service_res_item_t verify;
} palm_service_resources_t;

typedef void (*palm_service_result_cb_t)(const palm_service_result_t *result, void *user_data);

typedef struct {
    palm_service_result_cb_t result_cb;
    void *user_data;
    float detect_score_threshold;
    const palm_service_resources_t *resources;
} palm_service_config_t;

int palm_service_init(const palm_service_config_t *config);
int palm_service_start(void);
int palm_service_stop(void);
int palm_service_deinit(void);
int palm_service_submit_frame(const palm_service_frame_t *frame);
int palm_service_load_features(const acomp_palm_feature_result_t *features, uint32_t count);
bool palm_service_is_running(void);
algo_state_t palm_service_get_state(void);

#ifdef __cplusplus
}
#endif
