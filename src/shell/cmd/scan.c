/*
 * Copyright (c) 2026, LISTENAI
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdio.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include "shell.h"
#include "stdint.h"
#include "string.h"
#include "cmd.h"
#include "pdk_msg.h"
#include "scan_server.h"

#define TAG "scan_cmd"
#include "lisa_log.h"

static int cmd_scan_start(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    LISA_LOGI(TAG, "Sending scan start command");
    pdk_msg_pub(PDK_MSG_SCAN_START, NULL, 0);

    return 0;
}

static int cmd_scan_stop(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    LISA_LOGI(TAG, "Sending scan stop command");
    pdk_msg_pub(PDK_MSG_SCAN_STOP, NULL, 0);

    return 0;
}

/* ============================================================================
 * Cutline callback shell command
 * ============================================================================ */

#define CUTLINE_SAVE_DIR "/SD:/scan_server/ocr/cutline"

static uint32_t s_cutline_index;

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

static void clear_cutline_dir(void)
{
    DIR *dp = opendir(CUTLINE_SAVE_DIR);
    if (!dp) {
        return;
    }

    char filepath[160];
    struct dirent *entry;

    while ((entry = readdir(dp)) != NULL) {
        if (entry->d_name[0] == '.') {
            continue;
        }
        snprintf(filepath, sizeof(filepath), "%s/%s", CUTLINE_SAVE_DIR, entry->d_name);
        unlink(filepath);
    }
    closedir(dp);
}

static void write_bmp_gray(FILE *fp, const uint8_t *data, uint32_t w, uint32_t h)
{
    /* BMP palette: 256 entries for 8-bit grayscale */
    uint32_t palette_size = 256 * 4;
    uint32_t row_stride = (w + 3) & ~3u; /* rows padded to 4-byte boundary */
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
    bih[0] = 40; /* biSize */
    bih[4] = w & 0xFF;
    bih[5] = (w >> 8) & 0xFF;
    bih[8] = h & 0xFF;
    bih[9] = (h >> 8) & 0xFF;
    bih[12] = 1; /* biPlanes */
    bih[14] = 8; /* biBitCount */
    /* biCompression = 0 (BI_RGB) */
    bih[20] = pixel_size & 0xFF;
    bih[21] = (pixel_size >> 8) & 0xFF;
    bih[22] = (pixel_size >> 16) & 0xFF;
    bih[23] = (pixel_size >> 24) & 0xFF;
    bih[32] = 0; /* biClrUsed = 256 (0 means max for 8-bit) */
    fwrite(bih, 1, sizeof(bih), fp);

    /* Grayscale palette: R=G=B=i, A=0 */
    for (int i = 0; i < 256; i++) {
        uint8_t entry[4] = {(uint8_t)i, (uint8_t)i, (uint8_t)i, 0};
        fwrite(entry, 1, 4, fp);
    }

    /* Pixel data: BMP stores rows bottom-to-top */
    uint8_t pad[3] = {0};
    uint32_t pad_bytes = row_stride - w;

    for (int y = (int)h - 1; y >= 0; y--) {
        fwrite(data + y * w, 1, w, fp);
        if (pad_bytes > 0) {
            fwrite(pad, 1, pad_bytes, fp);
        }
    }
}

static void cutline_image_save_cb(const uint8_t *image_data, uint32_t width,
                                  uint32_t height, void *user_data)
{
    (void)user_data;

    char filepath[160];
    snprintf(filepath, sizeof(filepath), "%s/%04u.bmp",
             CUTLINE_SAVE_DIR, s_cutline_index);

    FILE *fp = fopen(filepath, "wb");
    if (!fp) {
        LISA_LOGE(TAG, "Failed to save cutline image: %s", filepath);
        return;
    }

    write_bmp_gray(fp, image_data, width, height);
    fclose(fp);

    LISA_LOGI(TAG, "Cutline image saved: %s (%ux%u)", filepath, width, height);
    s_cutline_index++;
}

static int cmd_scan_cutline_enable(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    /* Create directory and clear old files */
    mkdirs(CUTLINE_SAVE_DIR);
    clear_cutline_dir();
    s_cutline_index = 0;

    scan_server_set_cutline_cb(cutline_image_save_cb, NULL);

    LISA_LOGI(TAG, "Cutline callback enabled, images will be saved to %s",
              CUTLINE_SAVE_DIR);
    return 0;
}

static int cmd_scan_cutline_disable(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    scan_server_set_cutline_cb(NULL, NULL);

    LISA_LOGI(TAG, "Cutline callback disabled");
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 scan_start, cmd_scan_start, start scanning);

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 scan_stop, cmd_scan_stop, stop scanning);

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 scan_cutline_enable, cmd_scan_cutline_enable, enable cutline callback and save cutline images to SD);

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 scan_cutline_disable, cmd_scan_cutline_disable, disable cutline callback and restore normal scan flow);
