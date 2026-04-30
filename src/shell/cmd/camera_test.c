/*
 * Copyright (c) 2026, LISTENAI
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Shell commands for camera capture testing.
 * Directly uses lisa_camera driver API to capture frames outside of scanning.
 * Requires scan_cv_init() to have completed camera setup.
 */

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>

#include "FreeRTOS.h"
#include "task.h"

#include "shell.h"
#include "cmd.h"
#include "lisa_device.h"
#include "lisa_camera.h"

#define TAG "camera_test"
#include "lisa_log.h"

#define CAM_TEST_SAVE_DIR  "/SD:/camera_test"
#define CAM_CAPTURE_INTERVAL_MS  100

static struct {
    lisa_device_t *cam;
    TaskHandle_t task_handle;
    volatile bool running;
    bool save_to_sd;
    uint32_t frame_count;
} g_cam_test;

static void mkdirs(const char *path)
{
    char tmp[128];
    size_t len = strlen(path);

    if (len >= sizeof(tmp)) {
        return;
    }
    memcpy(tmp, path, len + 1);

    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
    mkdir(tmp, 0755);
}

static void write_bmp_gray(FILE *fp, const uint8_t *data, uint32_t w, uint32_t h)
{
    uint32_t palette_size = 256 * 4;
    uint32_t row_stride = (w + 3) & ~3u;
    uint32_t pixel_size = row_stride * h;
    uint32_t header_size = 14 + 40 + palette_size;
    uint32_t file_size = header_size + pixel_size;

    /* BITMAPFILEHEADER (14 bytes) */
    uint8_t bfh[14] = {0};
    bfh[0] = 'B'; bfh[1] = 'M';
    bfh[2] = file_size & 0xFF;
    bfh[3] = (file_size >> 8) & 0xFF;
    bfh[4] = (file_size >> 16) & 0xFF;
    bfh[5] = (file_size >> 24) & 0xFF;
    bfh[10] = header_size & 0xFF;
    bfh[11] = (header_size >> 8) & 0xFF;
    fwrite(bfh, 1, sizeof(bfh), fp);

    /* BITMAPINFOHEADER (40 bytes) */
    uint8_t bih[40] = {0};
    bih[0] = 40;
    bih[4] = w & 0xFF;
    bih[5] = (w >> 8) & 0xFF;
    bih[8] = h & 0xFF;
    bih[9] = (h >> 8) & 0xFF;
    bih[12] = 1;  /* biPlanes */
    bih[14] = 8;  /* biBitCount */
    bih[20] = pixel_size & 0xFF;
    bih[21] = (pixel_size >> 8) & 0xFF;
    bih[22] = (pixel_size >> 16) & 0xFF;
    bih[23] = (pixel_size >> 24) & 0xFF;
    fwrite(bih, 1, sizeof(bih), fp);

    /* Grayscale palette */
    for (int i = 0; i < 256; i++) {
        uint8_t entry[4] = {(uint8_t)i, (uint8_t)i, (uint8_t)i, 0};
        fwrite(entry, 1, 4, fp);
    }

    /* Pixel data (bottom-to-top) */
    uint8_t pad[3] = {0};
    uint32_t pad_bytes = row_stride - w;

    for (int y = (int)h - 1; y >= 0; y--) {
        fwrite(data + y * w, 1, w, fp);
        if (pad_bytes > 0) {
            fwrite(pad, 1, pad_bytes, fp);
        }
    }
}

static void cam_capture_task(void *pvParameters)
{
    (void)pvParameters;

    lisa_device_t *cam = g_cam_test.cam;
    bool first_frame = true;

    LISA_LOGI(TAG, "Capture task started");

    while (g_cam_test.running) {
        lisa_camera_fb_t *fb = NULL;
        int ret = lisa_camera_capture(cam, &fb);
        if (ret != 0 || !fb) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }

        /* 丢弃首帧 */
        if (first_frame) {
            first_frame = false;
            lisa_camera_release_fb(cam, fb);
            continue;
        }

        g_cam_test.frame_count++;

        LISA_LOGI(TAG, "Frame #%u: %ux%u, buf=%p",
                  g_cam_test.frame_count, fb->width, fb->height, fb->buf);

        if (g_cam_test.save_to_sd && g_cam_test.frame_count % 10 == 1) {
            char filepath[128];
            snprintf(filepath, sizeof(filepath), "%s/frame_%04u.bmp",
                     CAM_TEST_SAVE_DIR, g_cam_test.frame_count);

            FILE *fp = fopen(filepath, "wb");
            if (fp) {
                write_bmp_gray(fp, fb->buf, fb->width, fb->height);
                fclose(fp);
                LISA_LOGI(TAG, "Saved: %s", filepath);
            }
        }

        lisa_camera_release_fb(cam, fb);
    }

    /* 停止摄像头 */
    lisa_camera_stop(cam);
    LISA_LOGI(TAG, "Capture task stopped, total frames: %u", g_cam_test.frame_count);

    g_cam_test.task_handle = NULL;
    vTaskDelete(NULL);
}

static int cam_start_internal(bool save)
{
    if (g_cam_test.running) {
        LISA_LOGW(TAG, "Already running");
        return 0;
    }

    /* 获取摄像头设备句柄（scan_cv_init 已完成 setup + attach_bus） */
    lisa_device_t *cam = lisa_device_get("camera");
    if (!cam) {
        LISA_LOGE(TAG, "Camera device not found");
        return -1;
    }

    /* 启动摄像头 */
    int ret = lisa_camera_start(cam);
    if (ret != 0) {
        LISA_LOGE(TAG, "lisa_camera_start failed: %d", ret);
        return -1;
    }

    if (save) {
        mkdirs(CAM_TEST_SAVE_DIR);
    }

    g_cam_test.cam = cam;
    g_cam_test.frame_count = 0;
    g_cam_test.save_to_sd = save;
    g_cam_test.running = true;

    /* 创建采集任务 */
    BaseType_t xret = xTaskCreate(cam_capture_task, "cam_test", 4096, NULL, 5,
                                  &g_cam_test.task_handle);
    if (xret != pdPASS) {
        LISA_LOGE(TAG, "Failed to create capture task");
        g_cam_test.running = false;
        lisa_camera_stop(cam);
        return -1;
    }

    LISA_LOGI(TAG, "Camera capture started (save=%s)", save ? "yes" : "no");
    return 0;
}

static int cmd_cam_start(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return cam_start_internal(false);
}

static int cmd_cam_start_save(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return cam_start_internal(true);
}

static int cmd_cam_stop(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    if (!g_cam_test.running) {
        LISA_LOGW(TAG, "Not running");
        return 0;
    }

    g_cam_test.running = false;
    LISA_LOGI(TAG, "Stopping camera capture...");

    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 cam_start, cmd_cam_start, start camera capture without saving);

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 cam_start_save, cmd_cam_start_save, start camera capture and save frames to SD);

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 cam_stop, cmd_cam_stop, stop camera capture);
