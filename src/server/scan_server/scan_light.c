#include "scan_light.h"

#include "lisa_device.h"
#include "lisa_gpio.h"
#include "pinmux.h"

#define TAG "scan_light"
#include "lisa_log.h"

static lisa_device_t *s_scan_light_gpio;
static bool s_scan_light_ready;

int scan_light_init(void)
{
    int ret;

    s_scan_light_gpio = lisa_device_get(CAM_LED_DEVICE_NAME);
    if (s_scan_light_gpio == NULL) {
        LISA_LOGE(TAG, "scan light GPIO device not found: %s",
                  CAM_LED_DEVICE_NAME);
        s_scan_light_ready = false;
        return -1;
    }

    ret = lisa_gpio_configure(s_scan_light_gpio, CAM_LED_PIN,
                              LISA_GPIO_OUTPUT | LISA_GPIO_OUTPUT_INIT_LOW);
    if (ret != 0) {
        LISA_LOGE(TAG, "scan light GPIO configure failed: %d", ret);
        s_scan_light_ready = false;
        return ret;
    }

    s_scan_light_ready = true;
    ret = lisa_gpio_write_pin(s_scan_light_gpio, CAM_LED_PIN, LISA_GPIO_LOW);
    if (ret != 0) {
        LISA_LOGE(TAG, "scan light initial off failed: %d", ret);
        s_scan_light_ready = false;
        return ret;
    }

    LISA_LOGI(TAG, "scan light initialized");
    return 0;
}

int scan_light_set(bool on)
{
    int ret;

    if (!s_scan_light_ready) {
        ret = scan_light_init();
        if (ret != 0) {
            return ret;
        }
    }

    ret = lisa_gpio_write_pin(s_scan_light_gpio, CAM_LED_PIN,
                              on ? LISA_GPIO_HIGH : LISA_GPIO_LOW);
    if (ret != 0) {
        LISA_LOGW(TAG, "scan light set %s failed: %d",
                  on ? "on" : "off", ret);
    }

    return ret;
}
