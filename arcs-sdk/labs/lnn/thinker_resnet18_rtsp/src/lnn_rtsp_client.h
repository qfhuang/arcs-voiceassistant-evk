#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lnn_resnet18_real_ipc.h"

int lnn_mbox_init(void);
int lnn_ipc_mutex_init(void);
void lnn_ipc_lock(void);
void lnn_ipc_unlock(void);
void lnn_ipc_cache_flush(volatile lnn_resnet18_real_ipc_t *ipc);
void lnn_ipc_cache_invalidate(volatile lnn_resnet18_real_ipc_t *ipc);
bool lnn_ipc_ready_for_request(volatile lnn_resnet18_real_ipc_t *ipc);
int lnn_ipc_notify_ap(uint32_t seq);
void lnn_ipc_mark_status_dirty(void);
bool lnn_ipc_take_status_dirty(void);

void lnn_rtsp_process_yuyv_frame(const uint8_t *pixels, uint32_t width, uint32_t height);
