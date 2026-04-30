#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "sysheap.h"

#include "lisa_device.h"
#include "lisa_camera.h"
#include "lisa_flash.h"

#include "app_usb_cdc.h"
#include "scan_calib.h"
#include "scan_light.h"

#define TAG "scan_calib"
#include "lisa_log.h"

#define SCAN_CALIB_FLASH_SECTOR     0x1000
#define SCAN_CALIB_PARAMS_MAGIC     0x43414C42  /* "CALB" */

typedef struct {
    uint32_t magic;
    int16_t coord_x;
    int16_t coord_y;
    uint8_t brightness;
    uint8_t reserved[3];
} scan_calib_params_t;

#define SCAN_CALIB_CAMERA_NAME      "camera"
#define SCAN_CALIB_FRAME_WIDTH      96
#define SCAN_CALIB_FRAME_HEIGHT     240
#define SCAN_CALIB_BMP_HDR_SIZE     54
#define SCAN_CALIB_BMP_PALETTE_SIZE (256 * 4)
#define SCAN_CALIB_BMP_SIZE         (SCAN_CALIB_BMP_HDR_SIZE + \
                                     SCAN_CALIB_BMP_PALETTE_SIZE + \
                                     (SCAN_CALIB_FRAME_WIDTH * SCAN_CALIB_FRAME_HEIGHT))
#define SCAN_CALIB_PACKET_SIZE      (8 + SCAN_CALIB_BMP_SIZE)
#define SCAN_CALIB_COORD_STEP       1
#define SCAN_CALIB_GAINCEILING_REG  0x87
#define SCAN_CALIB_BRIGHTNESS_TO_REG(val)   ((val) >= 100 ? 0x3f : (0x3f * (val) / 100))
#define SCAN_CALIB_BRIGHTNESS_TO_VAL(val)   ((val) >= 0x3f ? 100 : (100 * (val) / 0x3f))

typedef struct {
    lisa_device_t *camera_dev;
    SemaphoreHandle_t lock;
    int16_t coord_x;
    int16_t coord_y;
    uint8_t brightness;
    bool camera_started;
    bool streaming;
    bool drop_first_frame;
    uint32_t capture_timeout_count;
    uint32_t image_sent_count;
    uint8_t *packet_buf;
} scan_calib_ctx_t;

static scan_calib_ctx_t g_scan_calib = {
    .camera_dev = NULL,
    .lock = NULL,
    .coord_x = 0,
    .coord_y = 0,
    .brightness = 50,
    .camera_started = false,
    .streaming = false,
    .drop_first_frame = true,
};

static void write_le16(uint8_t *dst, uint16_t value)
{
    dst[0] = (uint8_t)(value & 0xff);
    dst[1] = (uint8_t)((value >> 8) & 0xff);
}

static void write_le32(uint8_t *dst, uint32_t value)
{
    dst[0] = (uint8_t)(value & 0xff);
    dst[1] = (uint8_t)((value >> 8) & 0xff);
    dst[2] = (uint8_t)((value >> 16) & 0xff);
    dst[3] = (uint8_t)((value >> 24) & 0xff);
}

static int scan_calib_apply_brightness_locked(void)
{
    if (g_scan_calib.camera_dev == NULL) {
        return -1;
    }

    uint8_t reg_val = SCAN_CALIB_BRIGHTNESS_TO_REG(g_scan_calib.brightness);
    int ret = lisa_camera_set_reg(g_scan_calib.camera_dev,
                                  SCAN_CALIB_GAINCEILING_REG, 0xFF, reg_val);
    if (ret != 0) {
        LISA_LOGW(TAG, "set gainceiling reg failed: %d", ret);
    } else {
        LISA_LOGI(TAG, "set gainceiling: brightness=%u reg=0x%02x",
                  g_scan_calib.brightness, reg_val);
    }
    return ret;
}

static int scan_calib_apply_crop_locked(void)
{
    lisa_camera_crop_t crop = {
        .x = g_scan_calib.coord_x,
        .y = g_scan_calib.coord_y,
        .width = SCAN_CALIB_FRAME_WIDTH,
        .height = SCAN_CALIB_FRAME_HEIGHT,
    };

    if (g_scan_calib.camera_dev == NULL) {
        return -1;
    }

    return lisa_camera_set_crop(g_scan_calib.camera_dev, &crop);
}

static int scan_calib_build_packet_locked(const lisa_camera_fb_t *fb)
{
    uint32_t pixel_bytes = SCAN_CALIB_FRAME_WIDTH * SCAN_CALIB_FRAME_HEIGHT;
    uint8_t *packet = g_scan_calib.packet_buf;
    uint8_t *bmp = packet + 8;
    uint8_t *pixels = bmp + SCAN_CALIB_BMP_HDR_SIZE + SCAN_CALIB_BMP_PALETTE_SIZE;

    if (packet == NULL || fb == NULL || fb->buf == NULL) {
        return -1;
    }

    if (fb->width != SCAN_CALIB_FRAME_WIDTH ||
        fb->height != SCAN_CALIB_FRAME_HEIGHT ||
        fb->len < pixel_bytes) {
        LISA_LOGE(TAG, "Unexpected frame: %ux%u len=%u",
                  fb->width, fb->height, fb->len);
        return -1;
    }

    /* Keep the on-wire magic compatible with the existing PC tool, which
     * compares the little-endian u32 value 0x494D4743. */
    write_le32(packet, 0x494D4743);
    write_le32(packet + 4, SCAN_CALIB_BMP_SIZE);

    memset(bmp, 0, SCAN_CALIB_BMP_HDR_SIZE + SCAN_CALIB_BMP_PALETTE_SIZE);

    bmp[0] = 'B';
    bmp[1] = 'M';
    write_le32(bmp + 2, SCAN_CALIB_BMP_SIZE);
    write_le32(bmp + 10, SCAN_CALIB_BMP_HDR_SIZE + SCAN_CALIB_BMP_PALETTE_SIZE);
    write_le32(bmp + 14, 40);
    write_le32(bmp + 18, SCAN_CALIB_FRAME_WIDTH);
    write_le32(bmp + 22, SCAN_CALIB_FRAME_HEIGHT);
    write_le16(bmp + 26, 1);
    write_le16(bmp + 28, 8);
    write_le32(bmp + 34, pixel_bytes);
    write_le32(bmp + 38, 2835);
    write_le32(bmp + 42, 2835);
    write_le32(bmp + 46, 256);
    write_le32(bmp + 50, 256);

    for (uint32_t i = 0; i < 256; i++) {
        uint8_t *palette = bmp + SCAN_CALIB_BMP_HDR_SIZE + i * 4;
        palette[0] = (uint8_t)i;
        palette[1] = (uint8_t)i;
        palette[2] = (uint8_t)i;
        palette[3] = 0;
    }

    for (uint32_t row = 0; row < SCAN_CALIB_FRAME_HEIGHT; row++) {
        const uint8_t *src = fb->buf + row * SCAN_CALIB_FRAME_WIDTH;
        uint8_t *dst = pixels + (SCAN_CALIB_FRAME_HEIGHT - 1 - row) * SCAN_CALIB_FRAME_WIDTH;
        memcpy(dst, src, SCAN_CALIB_FRAME_WIDTH);
    }

    return 0;
}

int scan_calib_init(void)
{
    memset(&g_scan_calib, 0, sizeof(g_scan_calib));
    g_scan_calib.brightness = 50;
    g_scan_calib.camera_dev = lisa_device_get(SCAN_CALIB_CAMERA_NAME);
    if (g_scan_calib.camera_dev == NULL) {
        LISA_LOGE(TAG, "camera device not found");
        return -1;
    }

    g_scan_calib.packet_buf = psram_malloc(SCAN_CALIB_PACKET_SIZE);
    if (g_scan_calib.packet_buf == NULL) {
        LISA_LOGE(TAG, "failed to allocate calibration packet buffer");
        return -1;
    }

    g_scan_calib.lock = xSemaphoreCreateMutex();
    if (g_scan_calib.lock == NULL) {
        LISA_LOGE(TAG, "failed to create calibration lock");
        psram_free(g_scan_calib.packet_buf);
        g_scan_calib.packet_buf = NULL;
        return -1;
    }

    return 0;
}

int scan_calib_activate(void)
{
    int ret;

    if (g_scan_calib.lock == NULL) {
        return -1;
    }

    xSemaphoreTake(g_scan_calib.lock, portMAX_DELAY);
    LISA_LOGI(TAG, "Applying crop: coord(%d,%d) %ux%u brightness=%u",
              g_scan_calib.coord_x, g_scan_calib.coord_y,
              SCAN_CALIB_FRAME_WIDTH, SCAN_CALIB_FRAME_HEIGHT,
              g_scan_calib.brightness);
    ret = scan_calib_apply_crop_locked();
    if (ret == 0) {
        scan_calib_apply_brightness_locked();
    }
    xSemaphoreGive(g_scan_calib.lock);

    if (ret != 0) {
        LISA_LOGW(TAG, "apply crop on activate failed: %d", ret);
    }

    return ret;
}

int scan_calib_set_brightness(uint8_t brightness)
{
    if (g_scan_calib.lock == NULL) {
        return -1;
    }

    xSemaphoreTake(g_scan_calib.lock, portMAX_DELAY);
    g_scan_calib.brightness = brightness;
    scan_calib_apply_brightness_locked();
    xSemaphoreGive(g_scan_calib.lock);
    return 0;
}

uint8_t scan_calib_get_brightness(void)
{
    uint8_t brightness = 0;

    if (g_scan_calib.lock == NULL) {
        return 0;
    }

    xSemaphoreTake(g_scan_calib.lock, portMAX_DELAY);
    brightness = g_scan_calib.brightness;
    xSemaphoreGive(g_scan_calib.lock);

    return brightness;
}

int scan_calib_get_coord(int16_t *x, int16_t *y)
{
    if (x == NULL || y == NULL || g_scan_calib.lock == NULL) {
        return -1;
    }

    xSemaphoreTake(g_scan_calib.lock, portMAX_DELAY);
    *x = g_scan_calib.coord_x;
    *y = g_scan_calib.coord_y;
    xSemaphoreGive(g_scan_calib.lock);
    return 0;
}

int scan_calib_set_coord(int16_t x, int16_t y, bool apply_now)
{
    int ret = 0;
    int16_t old_x;
    int16_t old_y;

    if (g_scan_calib.lock == NULL) {
        return -1;
    }

    xSemaphoreTake(g_scan_calib.lock, portMAX_DELAY);
    old_x = g_scan_calib.coord_x;
    old_y = g_scan_calib.coord_y;
    g_scan_calib.coord_x = x;
    g_scan_calib.coord_y = y;
    if (apply_now) {
        ret = scan_calib_apply_crop_locked();
        if (ret != 0) {
            g_scan_calib.coord_x = old_x;
            g_scan_calib.coord_y = old_y;
        }
    }
    xSemaphoreGive(g_scan_calib.lock);

    return ret;
}

int scan_calib_adjust_coord(uint8_t direction, bool apply_now)
{
    int16_t next_x;
    int16_t next_y;

    if (g_scan_calib.lock == NULL) {
        return -1;
    }

    xSemaphoreTake(g_scan_calib.lock, portMAX_DELAY);
    next_x = g_scan_calib.coord_x;
    next_y = g_scan_calib.coord_y;
    xSemaphoreGive(g_scan_calib.lock);

    switch (direction) {
    case SCAN_CALIB_COORD_Y_UP:
        next_y += SCAN_CALIB_COORD_STEP;
        break;
    case SCAN_CALIB_COORD_Y_DOWN:
        next_y -= SCAN_CALIB_COORD_STEP;
        break;
    case SCAN_CALIB_COORD_X_LEFT:
        next_x -= SCAN_CALIB_COORD_STEP;
        break;
    case SCAN_CALIB_COORD_X_RIGHT:
        next_x += SCAN_CALIB_COORD_STEP;
        break;
    default:
        return -1;
    }

    return scan_calib_set_coord(next_x, next_y, apply_now);
}

int scan_calib_save_params(void)
{
    lisa_device_t *flash = lisa_device_get("flash0");
    if (!flash || !lisa_device_ready(flash)) {
        LISA_LOGE(TAG, "flash device not ready");
        return -1;
    }

    scan_calib_params_t params = {
        .magic = SCAN_CALIB_PARAMS_MAGIC,
        .brightness = scan_calib_get_brightness(),
    };

    if (scan_calib_get_coord(&params.coord_x, &params.coord_y) != 0) {
        return -1;
    }

    int ret = lisa_flash_erase(flash, CONFIG_SCAN_CALIB_FLASH_OFFSET, SCAN_CALIB_FLASH_SECTOR);
    if (ret != 0) {
        LISA_LOGE(TAG, "flash erase failed: %d", ret);
        return ret;
    }

    ret = lisa_flash_write(flash, CONFIG_SCAN_CALIB_FLASH_OFFSET, &params, sizeof(params));
    if (ret != 0) {
        LISA_LOGE(TAG, "flash write failed: %d", ret);
        return ret;
    }

    LISA_LOGI(TAG, "Calibration params saved: coord(%d,%d) brightness=%u",
              params.coord_x, params.coord_y, params.brightness);
    return 0;
}

int scan_calib_load_params(void)
{
    lisa_device_t *flash = lisa_device_get("flash0");
    if (!flash || !lisa_device_ready(flash)) {
        LISA_LOGE(TAG, "flash device not ready");
        return -1;
    }

    scan_calib_params_t params;
    int ret = lisa_flash_read(flash, CONFIG_SCAN_CALIB_FLASH_OFFSET, &params, sizeof(params));
    if (ret != 0) {
        LISA_LOGE(TAG, "flash read failed: %d", ret);
        return ret;
    }

    if (params.magic != SCAN_CALIB_PARAMS_MAGIC) {
        LISA_LOGW(TAG, "No valid calibration params in flash");
        return -1;
    }

    scan_calib_set_coord(params.coord_x, params.coord_y, false);
    scan_calib_set_brightness(params.brightness);

    LISA_LOGI(TAG, "Calibration params loaded: coord(%d,%d) brightness=%u",
              params.coord_x, params.coord_y, params.brightness);
    return 0;
}

int scan_calib_send_coord_response(void)
{
    uint8_t resp[5];
    int16_t x = 0;
    int16_t y = 0;

    if (scan_calib_get_coord(&x, &y) != 0) {
        return -1;
    }

    resp[0] = SCAN_CALIB_RESP_COORD;
    resp[1] = (uint8_t)(x & 0xff);
    resp[2] = (uint8_t)((x >> 8) & 0xff);
    resp[3] = (uint8_t)(y & 0xff);
    resp[4] = (uint8_t)((y >> 8) & 0xff);

    return app_usb_cdc_send_raw(resp, sizeof(resp));
}

int scan_calib_send_brightness_response(void)
{
    uint8_t resp[2] = {
        SCAN_CALIB_RESP_BRIGHTNESS,
        scan_calib_get_brightness(),
    };

    return app_usb_cdc_send_raw(resp, sizeof(resp));
}

int scan_calib_send_save_result(bool success)
{
    uint8_t resp[2] = {
        SCAN_CALIB_RESP_SAVE_RESULT,
        success ? 0x00 : 0x01,
    };

    return app_usb_cdc_send_raw(resp, sizeof(resp));
}

int scan_calib_start_streaming(void)
{
    int ret = 0;

    if (g_scan_calib.lock == NULL) {
        return -1;
    }

    xSemaphoreTake(g_scan_calib.lock, portMAX_DELAY);
    if (!g_scan_calib.camera_started) {
        ret = scan_light_set(true);
        if (ret != 0) {
            xSemaphoreGive(g_scan_calib.lock);
            return ret;
        }

        ret = lisa_camera_start(g_scan_calib.camera_dev);
        if (ret == 0) {
            g_scan_calib.camera_started = true;
            g_scan_calib.drop_first_frame = true;
            g_scan_calib.capture_timeout_count = 0;
            g_scan_calib.image_sent_count = 0;
            LISA_LOGI(TAG, "Calibration camera started");
        } else {
            scan_light_set(false);
        }
    }
    if (ret == 0) {
        g_scan_calib.streaming = true;
    }
    xSemaphoreGive(g_scan_calib.lock);

    return ret;
}

int scan_calib_stop_streaming(void)
{
    int ret = 0;

    if (g_scan_calib.lock == NULL) {
        return -1;
    }

    xSemaphoreTake(g_scan_calib.lock, portMAX_DELAY);
    if (g_scan_calib.camera_started) {
        ret = lisa_camera_stop(g_scan_calib.camera_dev);
        if (ret != 0) {
            LISA_LOGW(TAG, "Calibration camera stop failed: %d", ret);
        }
        scan_light_set(false);
        g_scan_calib.camera_started = false;
    }
    if (g_scan_calib.streaming) {
        LISA_LOGI(TAG, "Calibration stream stop: sent=%lu timeout=%lu",
                  g_scan_calib.image_sent_count,
                  g_scan_calib.capture_timeout_count);
    }
    g_scan_calib.streaming = false;
    g_scan_calib.drop_first_frame = true;
    xSemaphoreGive(g_scan_calib.lock);

    return ret;
}

bool scan_calib_is_streaming(void)
{
    bool streaming = false;

    if (g_scan_calib.lock == NULL) {
        return false;
    }

    xSemaphoreTake(g_scan_calib.lock, portMAX_DELAY);
    streaming = g_scan_calib.streaming;
    xSemaphoreGive(g_scan_calib.lock);

    return streaming;
}

int scan_calib_stream_once(void)
{
    int ret;
    int send_ret;
    lisa_camera_fb_t *fb = NULL;

    if (g_scan_calib.lock == NULL) {
        return -1;
    }

    xSemaphoreTake(g_scan_calib.lock, portMAX_DELAY);
    if (!g_scan_calib.streaming || !g_scan_calib.camera_started) {
        xSemaphoreGive(g_scan_calib.lock);
        return 0;
    }

    ret = lisa_camera_capture(g_scan_calib.camera_dev, &fb);
    if (ret != 0 || fb == NULL) {
        if (ret == LISA_DEVICE_ERR_TIMEOUT) {
            g_scan_calib.capture_timeout_count++;
            if (g_scan_calib.capture_timeout_count <= 3 ||
                (g_scan_calib.capture_timeout_count % 20) == 0) {
                LISA_LOGW(TAG, "Calibration capture timeout, count=%lu",
                          g_scan_calib.capture_timeout_count);
            }
        } else {
            LISA_LOGW(TAG, "Calibration capture failed: ret=%d fb=%p", ret, fb);
        }
        xSemaphoreGive(g_scan_calib.lock);
        return 0;
    }

    if (g_scan_calib.drop_first_frame) {
        g_scan_calib.drop_first_frame = false;
        LISA_LOGI(TAG, "Drop first calibration frame");
        lisa_camera_release_fb(g_scan_calib.camera_dev, fb);
        xSemaphoreGive(g_scan_calib.lock);
        return 0;
    }

    ret = scan_calib_build_packet_locked(fb);
    lisa_camera_release_fb(g_scan_calib.camera_dev, fb);
    xSemaphoreGive(g_scan_calib.lock);
    if (ret != 0) {
        return ret;
    }

    send_ret = app_usb_cdc_send_raw(g_scan_calib.packet_buf, SCAN_CALIB_PACKET_SIZE);
    if (send_ret != 0) {
        LISA_LOGE(TAG, "Calibration image send failed: %d", send_ret);
        return send_ret;
    }

    g_scan_calib.image_sent_count++;
    if (g_scan_calib.image_sent_count <= 3 ||
        (g_scan_calib.image_sent_count % 20) == 0) {
        LISA_LOGI(TAG, "Calibration image sent, count=%lu", g_scan_calib.image_sent_count);
    }

    return 0;
}
