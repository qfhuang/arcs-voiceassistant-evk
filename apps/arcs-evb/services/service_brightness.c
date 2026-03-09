#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define TAG "brightness"

#include "lisa_log.h"
#include "lisa_display.h"
#include "lisa_kv.h"
#include "lisa_display.h"

#include "kv.h"
#include "IOMuxManager.h"
#include "Driver_I2C.h"
#include "board.h"

#define LCD_CS_PIN       5
#define LCD_SPI_CLK_PIN  3
#define LCD_SPI_DATA_PIN 1

/* Touch I2C 引脚定义 */
#define LISA_TOUCH_I2C_SDA_PORT CSK_IOMUX_PAD_A
#define LISA_TOUCH_I2C_SDA_PIN  22
#define LISA_TOUCH_I2C_SDA_FUNC 8

#define LISA_TOUCH_I2C_SCL_PORT CSK_IOMUX_PAD_A
#define LISA_TOUCH_I2C_SCL_PIN  23
#define LISA_TOUCH_I2C_SCL_FUNC 8

/* Touch GPIO 引脚定义 */
#define LISA_TOUCH_I2C_RST_PORT CSK_IOMUX_PAD_A
#define LISA_TOUCH_I2C_RST_PIN  25
#define LISA_TOUCH_I2C_RST_FUNC 0

#define LISA_TOUCH_I2C_INT_PORT CSK_IOMUX_PAD_A
#define LISA_TOUCH_I2C_INT_PIN  24
#define LISA_TOUCH_I2C_INT_FUNC 0

void lisa_gpioa_pinmux()
{
    IOMuxManager_PinConfigure(CSK_IOMUX_PAD_A, LCD_RST_PIN, CSK_IOMUX_FUNC_ALTER1);
    IOMuxManager_PinConfigure(LISA_TOUCH_I2C_RST_PORT, LISA_TOUCH_I2C_RST_PIN, LISA_TOUCH_I2C_RST_FUNC);
    IOMuxManager_PinConfigure(LISA_TOUCH_I2C_INT_PORT, LISA_TOUCH_I2C_INT_PIN, LISA_TOUCH_I2C_INT_FUNC);
}

void lisa_gpiob_pinmux()
{
    IOMuxManager_PinConfigure(CSK_IOMUX_PAD_B, LCD_TE_PIN, CSK_IOMUX_FUNC_DEFAULT);
    IOMuxManager_PinConfigure(CSK_IOMUX_PAD_B, LCD_CD_PIN, CSK_IOMUX_FUNC_DEFAULT);
    IOMuxManager_PinConfigure(CSK_IOMUX_PAD_B, LCD_CS_PIN, CSK_IOMUX_FUNC_DEFAULT);
}

void lisa_i2c0_pinmux()
{
    IOMuxManager_PinConfigure(LISA_TOUCH_I2C_SDA_PORT, LISA_TOUCH_I2C_SDA_PIN, LISA_TOUCH_I2C_SDA_FUNC);
    IOMuxManager_PinConfigure(LISA_TOUCH_I2C_SCL_PORT, LISA_TOUCH_I2C_SCL_PIN, LISA_TOUCH_I2C_SCL_FUNC);
}

void lisa_spi1_pinmux()
{
    IOMuxManager_PinConfigure(CSK_IOMUX_PAD_B, LCD_SPI_CLK_PIN, CSK_IOMUX_FUNC_ALTER6);
    IOMuxManager_PinConfigure(CSK_IOMUX_PAD_B, LCD_SPI_DATA_PIN, CSK_IOMUX_FUNC_ALTER6);
}

void lisa_pwm_pinmux()
{
    IOMuxManager_PinConfigure(CSK_IOMUX_PAD_A, LCD_PWM_PIN, CSK_IOMUX_FUNC_ALTER12);
}

#define BRIGHTNESS_INVERT  1
#define DEFAULT_BRIGHTNESS 70

static int s_brightness = DEFAULT_BRIGHTNESS;

void service_brightness_set(int brightness);
static lisa_device_t *s_display_device = NULL;

void service_brightness_init(void)
{
    s_display_device = lisa_device_get("display");
    if (!lisa_device_ready(s_display_device)) {
        LOGE("Display device not ready");
        s_display_device = NULL;
        return;
    }

    lisa_device_t *gpioa_dev = lisa_device_get("gpioa");
    lisa_device_t *gpiob_dev = lisa_device_get("gpiob");

    lisa_display_config_t display_config = {
        .bus_type = LISA_DISPLAY_BUS_SPI_4WIRE,
        .bus_config =
            {
                .spi_4wire =
                    {
                        .spi_dev = lisa_device_get("spi1"),
                        .cs_gpio = gpiob_dev,
                        .cs_pin = LCD_CS_PIN,
                        .dc_gpio = gpiob_dev,
                        .dc_pin = LCD_CD_PIN,
                        .spi_freq = 50 * 1000 * 1000,
                    },
            },
        .backlight =
            {
                .type = LISA_DISPLAY_BACKLIGHT_TYPE_PWM,
                .config.pwm =
                    {
                        .channel = 0,
                        .dev = lisa_device_get("pwm0"),
                        .freq = 2000,
                    },
            },
        .rst_gpio = gpioa_dev,
        .rst_pin = LCD_RST_PIN,
    };

    lisa_display_attach_bus(s_display_device, &display_config);

    int brightness = DEFAULT_BRIGHTNESS;
    if (lisa_kv_get_int(KV_KEY_USER_BRIGHTNESS, &brightness) != 0) {
        brightness = DEFAULT_BRIGHTNESS;
    }
    lisa_display_blanking_on(s_display_device);
    service_brightness_set(brightness);

    LOGI("Brightness service initialized");
}

void service_brightness_set(int brightness)
{
    if (brightness < 0) {
        brightness = 0;
    }
    if (brightness > 100) {
        brightness = 100;
    }

    s_brightness = brightness;
    lisa_kv_set_int(KV_KEY_USER_BRIGHTNESS, brightness);

    if (s_display_device) {
        int hw_brightness = brightness;
#if BRIGHTNESS_INVERT
        hw_brightness = 100 - brightness;
#endif
        lisa_display_set_brightness(s_display_device, hw_brightness);
        LOGI("Brightness set to %d (hw: %d)", brightness, hw_brightness);
    } else {
        LOGW("Display device not available");
    }
}

void service_brightness_set_no_save(int brightness)
{
    if (brightness < 0) {
        brightness = 0;
    }
    if (brightness > 100) {
        brightness = 100;
    }

    s_brightness = brightness;

    if (s_display_device) {
        int hw_brightness = brightness;
#if BRIGHTNESS_INVERT
        hw_brightness = 100 - brightness;
#endif
        lisa_display_set_brightness(s_display_device, hw_brightness);
    } else {
        LOGW("Display device not available");
    }
}

void service_brightness_save(void)
{
    lisa_kv_set_int(KV_KEY_USER_BRIGHTNESS, s_brightness);
    LOGI("Brightness %d saved to flash", s_brightness);
}

int service_brightness_get(void)
{
    int brightness = DEFAULT_BRIGHTNESS;

    if (lisa_kv_get_int(KV_KEY_USER_BRIGHTNESS, &brightness) != 0) {
        brightness = DEFAULT_BRIGHTNESS;
    }

    return brightness;
}
