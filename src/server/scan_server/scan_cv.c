#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include "lisa_device.h"
#include "lisa_camera.h"
#include "IOMuxManager.h"
#include "acomp_cv.h"
#include "acomp_stream_ipc.h"
#include "scan_calib.h"
#include "scan_cv.h"
#include "scan_light.h"

#ifdef CONFIG_ACOMP_RESMGR
#include "resmgr.h"
#endif

#define TAG "scan_cv"
#include "lisa_log.h"

/* Camera hardware configuration */
#define CAMERA_MCLK_PAD         CSK_IOMUX_PAD_A
#define CAMERA_MCLK_PIN         26
#define CAMERA_PWDN_PIN         9
#define CAMERA_XCLK_FREQ_HZ     (25 * 1000 * 1000)

/* SPI camera pins */
#define SPI_CAM_CS_PIN          22
#define SPI_CAM_DMA_CHANNEL     0

/* Image dimensions */
#define OCR_IMG_WIDTH           96
#define OCR_IMG_HEIGHT          240

/* CV stream configuration */
#define CV_STREAM_TX_CH_INDEX   0
#define CV_STREAM_TX_CH_CNAME   "stream.cv_image"
#define CV_FRAME_HDR_SIZE       (5 * sizeof(uint32_t))
#define CV_STREAM_TX_NUM_DESCS  4

/* CV status codes */
#define CV_STATUS_BEGIN         0
#define CV_STATUS_CONTINUE      1
#define CV_STATUS_END           2

/* Resource storage types */
#define RES_STORAGE_FLASH       0
#define RES_STORAGE_SD          1

/* Resource indices */
#define CV_RES_STITCH           0
#define CV_RES_CUTLINE          1
#define CV_RES_OCR              2
#define CV_RES_COUNT            3

/* Pending FB management */
#define MAX_PENDING_FBS         3

typedef struct {
    lisa_camera_fb_t *fb;
    uint32_t addr;
} pending_fb_t;

/* Module state */
static struct {
    lisa_device_t *camera_dev;
    SemaphoreHandle_t ocr_done_sem;
    char ocr_result[512];
    bool ocr_result_ready;
    pending_fb_t pending_fbs[MAX_PENDING_FBS];
    int fuid;              /* Frame unique ID counter */
    bool first_frame;      /* Skip first frame flag */
    bool capturing;        /* Capture in progress flag */
    scan_cutline_image_cb_t cutline_cb;
    void *cutline_cb_user_data;
} g_scan_cv;

/* OCR result wait timeout */
#define OCR_RESULT_TIMEOUT_MS   30000

/* Forward declarations */
int scan_cv_init(void);
int scan_cv_start_capture(void);
bool scan_cv_is_capturing(void);
int scan_cv_capture_one_frame(void);
int scan_cv_stop_capture(uint32_t timeout_ms);
const char *scan_cv_get_ocr_result(void);
void scan_cv_cleanup(void);

/* Pending FB management functions */

static void pending_fb_push(lisa_camera_fb_t *fb)
{
    taskENTER_CRITICAL();
    for (int i = 0; i < MAX_PENDING_FBS; i++) {
        if (g_scan_cv.pending_fbs[i].fb == NULL) {
            g_scan_cv.pending_fbs[i].fb = fb;
            g_scan_cv.pending_fbs[i].addr = (uint32_t)(uintptr_t)fb->buf;
            taskEXIT_CRITICAL();
            return;
        }
    }
    taskEXIT_CRITICAL();

    LISA_LOGE(TAG, "pending_fb_push: no slot, force release");
    lisa_camera_release_fb(g_scan_cv.camera_dev, fb);
}

static void pending_fb_release(uint32_t addr)
{
    lisa_camera_fb_t *fb_to_release = NULL;

    taskENTER_CRITICAL();
    for (int i = 0; i < MAX_PENDING_FBS; i++) {
        if (g_scan_cv.pending_fbs[i].addr == addr &&
            g_scan_cv.pending_fbs[i].fb != NULL) {
            fb_to_release = g_scan_cv.pending_fbs[i].fb;
            g_scan_cv.pending_fbs[i].fb = NULL;
            g_scan_cv.pending_fbs[i].addr = 0;
            break;
        }
    }
    taskEXIT_CRITICAL();

    if (fb_to_release) {
        lisa_camera_release_fb(g_scan_cv.camera_dev, fb_to_release);
    } else {
        LISA_LOGW(TAG, "pending_fb_release: addr=0x%08x not found", addr);
    }
}

static void pending_fb_release_all(void)
{
    lisa_camera_fb_t *fbs[MAX_PENDING_FBS] = {NULL};

    taskENTER_CRITICAL();
    for (int i = 0; i < MAX_PENDING_FBS; i++) {
        fbs[i] = g_scan_cv.pending_fbs[i].fb;
        g_scan_cv.pending_fbs[i].fb = NULL;
        g_scan_cv.pending_fbs[i].addr = 0;
    }
    taskEXIT_CRITICAL();

    for (int i = 0; i < MAX_PENDING_FBS; i++) {
        if (fbs[i] != NULL) {
            lisa_camera_release_fb(g_scan_cv.camera_dev, fbs[i]);
        }
    }
}

/* CV event callback */

static void cv_event_handler(uint32_t event, void *event_data,
                             uint32_t event_data_len, void *priv)
{
    (void)priv;

    if (event & CV_CB_EVENT_FRAME_DONE) {
        if (event_data && event_data_len >= sizeof(uint32_t)) {
            uint32_t fb_addr = *(uint32_t *)event_data;
            pending_fb_release(fb_addr);
        }
    }

    if (event & CV_CB_EVENT_OCR_RESULT) {
        if (event_data && event_data_len > 0) {
            uint32_t copy_len = event_data_len;
            if (copy_len >= sizeof(g_scan_cv.ocr_result)) {
                copy_len = sizeof(g_scan_cv.ocr_result) - 1;
            }

            memcpy(g_scan_cv.ocr_result, event_data, copy_len);
            g_scan_cv.ocr_result[copy_len] = '\0';
            g_scan_cv.ocr_result_ready = true;

            LISA_LOGI(TAG, "OCR result: %s", g_scan_cv.ocr_result);

            if (g_scan_cv.ocr_done_sem) {
                xSemaphoreGive(g_scan_cv.ocr_done_sem);
            }
        }
    }

    if (event & CV_CB_EVENT_STATUS) {
        if (event_data && event_data_len >= sizeof(uint32_t)) {
            uint32_t status = *(uint32_t *)event_data;
            LISA_LOGI(TAG, "CV status: %u", status);
        }
    }

    if (event & CV_CB_EVENT_IMG_SAVE) {
        if (event_data && event_data_len >= sizeof(cv_img_save_info_t)) {
            cv_img_save_info_t *img = (cv_img_save_info_t *)event_data;
            if (img->img_type == CV_IMG_TYPE_CUTLINE && g_scan_cv.cutline_cb) {
                uint32_t img_size = (uint32_t)img->width * img->height;
                HAL_InvalidateDCache_by_Addr((uint32_t *)(uintptr_t)img->img_addr, img_size);
                g_scan_cv.cutline_cb((const uint8_t *)(uintptr_t)img->img_addr,
                                     img->width, img->height,
                                     g_scan_cv.cutline_cb_user_data);
            }
        }
    }
}

/* Camera initialization */

static int scan_cv_camera_init(void)
{
    g_scan_cv.camera_dev = lisa_device_get("camera");
    if (!g_scan_cv.camera_dev) {
        LISA_LOGE(TAG, "camera device not found");
        return -1;
    }

    lisa_camera_config_t cam_cfg = {
        .hw_config = {
            .mclk_pad = CAMERA_MCLK_PAD,
            .mclk_pin = CAMERA_MCLK_PIN,
            .pwdn_gpio_dev = lisa_device_get("gpiob"),
            .pwdn_pin = CAMERA_PWDN_PIN,
            .pwdn_delay_us = 1,
            .xclk_delay_us = 1,
            .i2c_dev = lisa_device_get("i2c1"),
        },
        .xclk_freq_hz = CAMERA_XCLK_FREQ_HZ,
        .fb_count = 3,
        .enable_hmirror = false,
        .enable_vflip = false,
        .enable_colorbar = false,
    };

    int ret = lisa_camera_setup(g_scan_cv.camera_dev, &cam_cfg);
    if (ret != 0) {
        LISA_LOGE(TAG, "camera setup failed: %d", ret);
        return ret;
    }

    lisa_camera_bus_config_t bus_cfg = {
        .bus_type = LISA_CAMERA_BUS_SPI,
        .config.spi = {
            .spi_dev = lisa_device_get("spi0"),
            .spi_freq = 0,
            .spi_mode = 1,
            .spi_bit_order = 1,
            .cs_gpio = lisa_device_get("gpioa"),
            .cs_pin = SPI_CAM_CS_PIN,
        },
        .dma_channel = SPI_CAM_DMA_CHANNEL,
        .pixel_format = LISA_CAMERA_PIXFMT_GRAY,
        .width = OCR_IMG_WIDTH,
        .height = OCR_IMG_HEIGHT,
    };

    ret = lisa_camera_attach_bus(g_scan_cv.camera_dev, &bus_cfg);
    if (ret != 0) {
        LISA_LOGE(TAG, "camera attach bus failed: %d", ret);
        return ret;
    }

    LISA_LOGI(TAG, "camera init ok");
    return 0;
}

/* CV resource preparation */

static int scan_cv_prepare_resources(void)
{
    uint32_t size = sizeof(acomp_ipc_prepare_t) +
                    sizeof(acomp_res_item_t) * CV_RES_COUNT;
    acomp_ipc_prepare_t *prepare = pvPortMalloc(size);
    if (!prepare) {
        LISA_LOGE(TAG, "alloc prepare failed");
        return -1;
    }

    memset(prepare, 0, size);
    prepare->number = CV_RES_COUNT;

    /* Stitch model - no external resource */
    prepare->item[CV_RES_STITCH].index = CV_RES_STITCH;

    /* Cutline model - prefer Flash, fallback to eMMC */
    prepare->item[CV_RES_CUTLINE].index = CV_RES_CUTLINE;
#ifdef CONFIG_ACOMP_RESMGR
    uint32_t cutline_size = 0;
    void *cutline_addr = resmgr_get_item(RES_CV_CUTLINE, &cutline_size);
    if (cutline_addr && cutline_size > 0) {
        prepare->item[CV_RES_CUTLINE].attr.hdr.storage = RES_STORAGE_FLASH;
        prepare->item[CV_RES_CUTLINE].addr = (uint32_t)(uintptr_t)cutline_addr;
        prepare->item[CV_RES_CUTLINE].size = cutline_size;
        LISA_LOGI(TAG, "cutline: Flash XIP addr=%p size=%u",
                  cutline_addr, cutline_size);
    } else
#endif
    {
        prepare->item[CV_RES_CUTLINE].attr.hdr.storage = RES_STORAGE_SD;
        prepare->item[CV_RES_CUTLINE].addr = CONFIG_ACOMP_CV_RES_CUTLINE_EMMC_ADDR;
        prepare->item[CV_RES_CUTLINE].size = CONFIG_ACOMP_CV_RES_CUTLINE_SIZE;
        LISA_LOGI(TAG, "cutline: eMMC addr=0x%x size=%u",
                  CONFIG_ACOMP_CV_RES_CUTLINE_EMMC_ADDR,
                  CONFIG_ACOMP_CV_RES_CUTLINE_SIZE);
    }

    /* OCR model - always from eMMC */
    prepare->item[CV_RES_OCR].index = CV_RES_OCR;
    prepare->item[CV_RES_OCR].attr.hdr.storage = RES_STORAGE_SD;
    prepare->item[CV_RES_OCR].addr = CONFIG_ACOMP_CV_RES_OCR_EMMC_ADDR;
    prepare->item[CV_RES_OCR].size = CONFIG_ACOMP_CV_RES_OCR_SIZE;
    LISA_LOGI(TAG, "ocr: eMMC addr=0x%x size=%u",
              CONFIG_ACOMP_CV_RES_OCR_EMMC_ADDR,
              CONFIG_ACOMP_CV_RES_OCR_SIZE);

    int ret = acomp_cv_prepare(prepare);
    vPortFree(prepare);

    return ret;
}

/* CV stream initialization */

static int scan_cv_stream_init(void)
{
    acomp_stream_chn_create_desc_t desc = {
        .cname = CV_STREAM_TX_CH_CNAME,
        .direction = ACOMP_STREAM_DIRECTION_M2R,
        .index = CV_STREAM_TX_CH_INDEX,
        .buffer_size = CV_FRAME_HDR_SIZE,
        .num_descs = CV_STREAM_TX_NUM_DESCS,
        .kick_policy = 1,
    };

    return acomp_cv_stream_ch_enable(CV_STREAM_TX_CH_INDEX, &desc);
}

/* Send one frame header to AP via stream channel */

static int scan_cv_send_frame(uint32_t fb_addr, int fuid,
                              uint16_t w, uint16_t h, uint32_t cv_status)
{
    uint32_t buf_size = 0;
    uint16_t desc_idx = 0;

    uint8_t *buf = acomp_cv_stream_tx_buffer_alloc(
        CV_STREAM_TX_CH_INDEX, &buf_size, &desc_idx);
    if (!buf || buf_size < CV_FRAME_HDR_SIZE) {
        LISA_LOGE(TAG, "stream tx alloc fail: buf=%p size=%u",
                  buf, buf_size);
        return -1;
    }

    uint32_t *hdr = (uint32_t *)buf;
    hdr[0] = cv_status;
    hdr[1] = (uint32_t)fuid;
    hdr[2] = w;
    hdr[3] = h;
    hdr[4] = fb_addr;

    return acomp_cv_stream_tx_buffer_submit(
        CV_STREAM_TX_CH_INDEX, buf, CV_FRAME_HDR_SIZE, desc_idx);
}

/* Start camera capture and CV processing */

int scan_cv_start_capture(void)
{
    if (!g_scan_cv.ocr_done_sem) {
        LISA_LOGE(TAG, "ocr_done_sem not initialized");
        return -1;
    }

    if (g_scan_cv.capturing) {
        return 0;  /* Already started - return success (idempotent) */
    }

    /* Reset OCR state */
    g_scan_cv.ocr_result_ready = false;
    g_scan_cv.ocr_result[0] = '\0';
    g_scan_cv.fuid = 0;
    g_scan_cv.first_frame = true;
    xSemaphoreTake(g_scan_cv.ocr_done_sem, 0);

    /* Start CV algorithm */
    int ret = acomp_cv_start();
    if (ret != 0) {
        LISA_LOGE(TAG, "acomp_cv_start failed: %d", ret);
        return -1;
    }

    /* Apply calibration crop before starting camera */
    scan_calib_activate();

    ret = scan_light_set(true);
    if (ret != 0) {
        LISA_LOGE(TAG, "scan light on failed: %d", ret);
        acomp_cv_stop();
        return -1;
    }

    /* Start camera */
    ret = lisa_camera_start(g_scan_cv.camera_dev);
    if (ret != 0) {
        LISA_LOGE(TAG, "lisa_camera_start failed: %d", ret);
        scan_light_set(false);
        acomp_cv_stop();
        return -1;
    }

    g_scan_cv.capturing = true;
    LISA_LOGI(TAG, "capture started");
    return 0;
}

bool scan_cv_is_capturing(void)
{
    return g_scan_cv.capturing;
}

/* Capture and send one frame (non-blocking) */

int scan_cv_capture_one_frame(void)
{
    if (!g_scan_cv.capturing) {
        LISA_LOGW(TAG, "capture not in progress");
        return -1;
    }

    lisa_camera_fb_t *fb = NULL;
    int ret = lisa_camera_capture(g_scan_cv.camera_dev, &fb);
    if (ret != 0 || !fb) {
        return 1; /* No frame available */
    }

    /* Skip first frame (camera data not stable) */
    if (g_scan_cv.first_frame) {
        g_scan_cv.first_frame = false;
        lisa_camera_release_fb(g_scan_cv.camera_dev, fb);
        return 0;
    }

    uint32_t status = (g_scan_cv.fuid == 0) ? CV_STATUS_BEGIN : CV_STATUS_CONTINUE;
    uint32_t fb_addr = (uint32_t)(uintptr_t)fb->buf;

    pending_fb_push(fb);
    ret = scan_cv_send_frame(fb_addr, g_scan_cv.fuid, fb->width, fb->height, status);
    if (ret != 0) {
        LISA_LOGE(TAG, "send frame[%d] fail: %d", g_scan_cv.fuid, ret);
        pending_fb_release(fb_addr);
        return -1;
    }

    g_scan_cv.fuid++;
    return 0;
}

/* Stop capture and wait for OCR result */

int scan_cv_stop_capture(uint32_t timeout_ms)
{
    if (!g_scan_cv.capturing) {
        LISA_LOGW(TAG, "capture not in progress");
        return -1;
    }

    LISA_LOGI(TAG, "capture done: %d frames", g_scan_cv.fuid);

    /* Stop camera before turning the paired scan light off. */
    int stop_ret = lisa_camera_stop(g_scan_cv.camera_dev);
    if (stop_ret != 0) {
        LISA_LOGW(TAG, "lisa_camera_stop failed: %d", stop_ret);
    }
    scan_light_set(false);

    /* Send END frame to trigger OCR processing on AP side */
    scan_cv_send_frame(0, 0, OCR_IMG_WIDTH, OCR_IMG_HEIGHT, CV_STATUS_END);

    /* Release all pending FBs */
    pending_fb_release_all();

    g_scan_cv.capturing = false;

    /* Wait for OCR result before stopping CV — AP needs to finish processing */
    int ret = 0;
    if (xSemaphoreTake(g_scan_cv.ocr_done_sem,
                       pdMS_TO_TICKS(timeout_ms)) != pdPASS) {
        LISA_LOGE(TAG, "OCR result timeout");
        ret = -1;
    } else {
        LISA_LOGI(TAG, "OCR result ready");
    }

    /* Stop CV after OCR completes (or times out) */
    acomp_cv_stop();

    return ret;
}

/* Public API */

int scan_cv_init(void)
{
    memset(&g_scan_cv, 0, sizeof(g_scan_cv));

    g_scan_cv.ocr_done_sem = xSemaphoreCreateBinary();
    if (!g_scan_cv.ocr_done_sem) {
        LISA_LOGE(TAG, "create ocr_done_sem failed");
        return -1;
    }

    int ret = scan_cv_camera_init();
    if (ret != 0) {
        vSemaphoreDelete(g_scan_cv.ocr_done_sem);
        g_scan_cv.ocr_done_sem = NULL;
        return ret;
    }

    ret = acomp_cv_init();
    if (ret != 0) {
        LISA_LOGE(TAG, "acomp_cv_init failed: %d", ret);
        vSemaphoreDelete(g_scan_cv.ocr_done_sem);
        g_scan_cv.ocr_done_sem = NULL;
        return ret;
    }

    ret = acomp_cv_add_callback(CV_CB_EVENT_OCR_RESULT |
                                 CV_CB_EVENT_STATUS |
                                 CV_CB_EVENT_FRAME_DONE |
                                 CV_CB_EVENT_IMG_SAVE,
                                 cv_event_handler, NULL);
    if (ret != 0) {
        LISA_LOGE(TAG, "acomp_cv_add_callback failed: %d", ret);
        vSemaphoreDelete(g_scan_cv.ocr_done_sem);
        g_scan_cv.ocr_done_sem = NULL;
        return ret;
    }

    ret = scan_cv_prepare_resources();
    if (ret != 0) {
        LISA_LOGE(TAG, "scan_cv_prepare_resources failed: %d", ret);
        vSemaphoreDelete(g_scan_cv.ocr_done_sem);
        return ret;
    }

    ret = scan_cv_stream_init();
    if (ret != 0) {
        LISA_LOGE(TAG, "scan_cv_stream_init failed: %d", ret);
        vSemaphoreDelete(g_scan_cv.ocr_done_sem);
        return ret;
    }

    LISA_LOGI(TAG, "scan_cv_init ok");
    return 0;
}

const char *scan_cv_get_ocr_result(void)
{
    return g_scan_cv.ocr_result_ready ? g_scan_cv.ocr_result : NULL;
}

void scan_cv_cleanup(void)
{
    /* Only reset per-scan state; keep semaphore, callback, and camera
     * infrastructure alive so the next scan can reuse them. */
    g_scan_cv.ocr_result_ready = false;
    g_scan_cv.ocr_result[0] = '\0';
    g_scan_cv.fuid = 0;
    g_scan_cv.first_frame = true;
    g_scan_cv.capturing = false;

    LISA_LOGI(TAG, "scan_cv_cleanup ok");
}

void scan_cv_set_cutline_cb(scan_cutline_image_cb_t cb, void *user_data)
{
    g_scan_cv.cutline_cb = cb;
    g_scan_cv.cutline_cb_user_data = user_data;
}
