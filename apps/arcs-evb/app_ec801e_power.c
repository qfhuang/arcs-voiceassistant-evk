#define TAG "801E_MODULE"

#include "FreeRTOS.h"
#include "task.h"

#include "IOMuxManager.h"
#include "lisa_device.h"
#include "lisa_gpio.h"
#include "lisa_log.h"
#include "sys_init.h"

#define EC801E_POWER_GPIO_NAME       "gpioa"
#define EC801E_POWER_PIN             23
#define EC801E_RESET_PIN             6
#define EC801E_POWER_ON_PULSE_MS     600
#define EC801E_POWER_OFF_PULSE_MS    700

static lisa_device_t *s_power_gpio;

static int ec801e_power_gpio_init(void)
{
    IOMuxManager_PinConfigure(CSK_IOMUX_PAD_A, EC801E_POWER_PIN, CSK_IOMUX_FUNC_DEFAULT);
    IOMuxManager_PinConfigure(CSK_IOMUX_PAD_A, EC801E_RESET_PIN, CSK_IOMUX_FUNC_DEFAULT);

    s_power_gpio = lisa_device_get(EC801E_POWER_GPIO_NAME);
    if (!lisa_device_ready(s_power_gpio)) {
        LOGE("Power GPIO device %s not ready", EC801E_POWER_GPIO_NAME);
        return -1;
    }

    if (lisa_gpio_configure(s_power_gpio, EC801E_POWER_PIN,
                            LISA_GPIO_OUTPUT | LISA_GPIO_OUTPUT_INIT_LOW) != 0) {
        LOGE("Failed to configure PA%d as 801E power key", EC801E_POWER_PIN);
        return -1;
    }

    if (lisa_gpio_configure(s_power_gpio, EC801E_RESET_PIN,
                            LISA_GPIO_OUTPUT | LISA_GPIO_OUTPUT_INIT_LOW) != 0) {
        LOGE("Failed to configure PA%d as 801E reset", EC801E_RESET_PIN);
        return -1;
    }

    LOGI("Power key initialized: PA%d idle LOW", EC801E_POWER_PIN);
    LOGI("Reset pin initialized: PA%d idle LOW", EC801E_RESET_PIN);
    return 0;
}

static int ec801e_power_key_pulse(uint32_t pulse_ms)
{
    if (s_power_gpio == NULL && ec801e_power_gpio_init() != 0) {
        return -1;
    }

    LOGI("Power key pulse HIGH for %u ms", pulse_ms);
    lisa_gpio_write_pin(s_power_gpio, EC801E_POWER_PIN, LISA_GPIO_HIGH);
    vTaskDelay(pdMS_TO_TICKS(pulse_ms));
    lisa_gpio_write_pin(s_power_gpio, EC801E_POWER_PIN, LISA_GPIO_LOW);
    LOGI("Power key pulse completed");

    return 0;
}

int app_ec801e_power_on(void)
{
    return ec801e_power_key_pulse(EC801E_POWER_ON_PULSE_MS);
}

int app_ec801e_power_off(void)
{
    return ec801e_power_key_pulse(EC801E_POWER_OFF_PULSE_MS);
}

static int app_ec801e_auto_power_on(void)
{
#if defined(CONFIG_APP_4G_USB_ECM_MODE) && CONFIG_APP_4G_USB_ECM_MODE
    /*
     * Customer board wiring:
     * - module off: PA23 HIGH >= 500 ms powers EC801E on
     * - module on:  PA23 HIGH >= 650 ms powers EC801E off
     * Keep the boot pulse between those thresholds so an already-on module is
     * not intentionally powered down.
     */
    (void)app_ec801e_power_on();
#endif
    return 0;
}

SYS_INIT(app_ec801e_auto_power_on, SYS_INIT_LEVEL_PRE_APPLICATION, 55);
