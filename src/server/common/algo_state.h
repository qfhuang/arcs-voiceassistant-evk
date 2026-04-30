#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    ALGO_STATE_UNINIT = 0,
    ALGO_STATE_STOPPED,
    ALGO_STATE_STARTING,
    ALGO_STATE_RUNNING,
    ALGO_STATE_STOPPING,
    ALGO_STATE_ERROR,
} algo_state_t;

static inline bool algo_state_is_running(algo_state_t state)
{
    return state == ALGO_STATE_RUNNING;
}

#ifdef __cplusplus
}
#endif
