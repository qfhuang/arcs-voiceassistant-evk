#ifndef TASK_H
#define TASK_H

#include "FreeRTOS.h"

static inline void vTaskDelay(TickType_t ticks)
{
    (void)ticks;
}

#endif
