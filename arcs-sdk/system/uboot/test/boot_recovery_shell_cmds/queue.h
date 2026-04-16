#ifndef QUEUE_H
#define QUEUE_H

#include <stddef.h>

#include "FreeRTOS.h"

typedef struct test_queue *QueueHandle_t;

QueueHandle_t xQueueCreate(size_t length, size_t item_size);
BaseType_t xQueueSend(QueueHandle_t queue, const void *item, TickType_t ticks_to_wait);
BaseType_t xQueueReceive(QueueHandle_t queue, void *item, TickType_t ticks_to_wait);
void vQueueDelete(QueueHandle_t queue);

#endif
