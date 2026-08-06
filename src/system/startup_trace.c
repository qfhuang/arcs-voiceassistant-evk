#include "startup_trace.h"

#include <stdbool.h>
#include <stdint.h>

#include "lisa_log.h"
#include "lisa_time.h"

#define TAG "boot_trace"

static bool s_trace_started;
static uint32_t s_trace_start_ms;
static uint32_t s_trace_last_ms;

void startup_trace_mark(const char *stage)
{
    uint32_t now_ms = (uint32_t)lisa_os_get_tick_ms();

    if (stage == NULL) {
        stage = "unknown";
    }

    if (!s_trace_started) {
        s_trace_started = true;
        s_trace_start_ms = now_ms;
        s_trace_last_ms = now_ms;
    }

    LISA_LOGI(TAG, "BOOTTRACE stage=%s now_ms=%u elapsed_ms=%u delta_ms=%u",
              stage,
              now_ms,
              now_ms - s_trace_start_ms,
              now_ms - s_trace_last_ms);
    s_trace_last_ms = now_ms;
}
