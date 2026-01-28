#pragma once

#include <stdint.h>

struct wakeup_algo_res {
    uint8_t *addr;
    uint32_t size;
};

struct wakeup_algo_resources {
    struct wakeup_algo_res mlp;
    struct wakeup_algo_res wrap;
};

typedef enum{
    APP_WAKEUP_SENSITIVITY_LEVEL_0 = 0, /*low*/
    APP_WAKEUP_SENSITIVITY_LEVEL_1,     /*medium*/
    APP_WAKEUP_SENSITIVITY_LEVEL_2      /*high*/
}app_wakeup_sensitivity_level_e;

int app_wakeup_init(struct wakeup_algo_resources *res);
int app_wakeup_sensitivity_level_set(app_wakeup_sensitivity_level_e level);
app_wakeup_sensitivity_level_e app_wakeup_sensitivity_level_get(void);