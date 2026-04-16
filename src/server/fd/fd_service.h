#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "acomp_fd.h"
#include "algo_state.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int x;
    int y;
    int w;
    int h;
} fd_service_rect_t;

typedef struct {
    float yaw;
    float pitch;
    float roll;
} fd_service_pose_t;

typedef struct {
    float scores[2];
    int status;
} fd_service_live_result_t;

typedef struct {
    uint32_t results_count;
    bool has_face;
    uint32_t max_face_index;
    fd_service_rect_t face_rect;
    float face_score;
    int align_point_count;
    fd_service_pose_t pose;
    fd_service_live_result_t live_result;
    int face_id;
    int feature_count;
    int compare_count;
    float compare_scores[ACOMP_FD_MAX_RESULT_CNT];
} fd_service_result_t;

typedef struct {
    const uint8_t *data;
    uint32_t index;
    uint32_t length;
    uint16_t width;
    uint16_t height;
    acomp_fd_pixel_format format;
} fd_service_frame_t;

typedef void (*fd_service_result_cb_t)(const fd_service_result_t *result, void *user_data);

typedef struct {
    fd_service_result_cb_t result_cb;
    void *user_data;
    bool enable_live_detect;
    float live_score_threshold;
    float detect_score_threshold;
} fd_service_config_t;

int fd_service_init(const fd_service_config_t *config);
int fd_service_start(void);
int fd_service_stop(void);
int fd_service_deinit(void);
int fd_service_submit_frame(const fd_service_frame_t *frame);
bool fd_service_is_running(void);
algo_state_t fd_service_get_state(void);

#ifdef __cplusplus
}
#endif
