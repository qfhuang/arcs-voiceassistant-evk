#define LOG_TAG "pb3_power_key"

#include <stdbool.h>
#include <stdint.h>

#include "Driver_GPIO.h"
#include "FreeRTOS.h"
#include "IOMuxManager.h"
#include "PowerManager.h"
#include "arcs_ap.h"
#include "lisa_log.h"
#include "task.h"

#define POWER_KEY_PIN              4U
#define POWER_KEY_MASK             (1UL << POWER_KEY_PIN)
#define POWER_LATCH_PIN            3U
#define POWER_KEY_HOLD_MS          3000U
#define POWER_KEY_POLL_MS          10U
#define POWER_KEY_RELEASE_FILTER_MS 100U
#define POWER_OFF_LOG_DELAY_MS     100U
#define POWER_KEY_RELEASE_SAMPLES  (POWER_KEY_RELEASE_FILTER_MS / POWER_KEY_POLL_MS)

static void power_key_input_configure(void)
{
    IOMuxManager_PinConfigure(CSK_IOMUX_PAD_B, POWER_KEY_PIN,
                              CSK_IOMUX_FUNC_DEFAULT);
    IOMuxManager_ModeConfigure(CSK_IOMUX_PAD_B, POWER_KEY_PIN,
                               HAL_IOMUX_PULLUP_MODE);

    GPIO_Initialize(GPIOB(), NULL, NULL);
    GPIO_SetDir(GPIOB(), POWER_KEY_MASK, CSK_GPIO_DIR_INPUT);
    GPIO_Control(GPIOB(),
                 CSK_GPIO_MODE_PULL_UP | CSK_GPIO_DEBOUNCE_ENABLE |
                     CSK_GPIO_DEBOUNCE_CLK_PCLK,
                 POWER_KEY_MASK);
    GPIO_Control(GPIOB(), CSK_GPIO_DEBOUNCE_SCALE, 0xff);
}

static bool power_key_is_pressed(void)
{
    return GPIO_PinRead(GPIOB(), POWER_KEY_MASK) == 0;
}

static void power_latch_set(bool on)
{
    AON_IOMuxManager_PinForce(CSK_IOMUX_PAD_B, POWER_LATCH_PIN,
                              on ? HAL_IOMUX_FORCE_OUT_HIGH
                                 : HAL_IOMUX_FORCE_OUT_LOW);
}

static bool power_latch_was_on(void)
{
    const uint32_t value = IP_AON_IOMUX->REG_PAD_AON_GPIOB_03.all;
    const uint32_t force_high = (1UL << 24) | (1UL << 23) | (1UL << 22);

    return (value & force_high) == force_high;
}

static const char *reset_cause_name(pmu_rstsrc_t cause)
{
    switch (cause) {
    case PMU_RST_POR:
        return "POR";
    case PMU_RST_AON:
        return "AON";
    case PMU_RST_CP_WDT:
        return "CP_WDT";
    case PMU_RST_CMN:
        return "CMN";
    case PMU_RST_CP_SW:
        return "CP_SW";
    case PMU_RST_AP_SW_WDT:
        return "AP_SW_WDT";
    case PMU_RST_NONE:
    default:
        return "NONE";
    }
}

static void wait_for_key_release(void)
{
    uint32_t released_samples = 0;

    while (released_samples < POWER_KEY_RELEASE_SAMPLES) {
        if (power_key_is_pressed()) {
            released_samples = 0;
        } else {
            ++released_samples;
        }

        vTaskDelay(pdMS_TO_TICKS(POWER_KEY_POLL_MS));
    }
}

static void wait_for_long_press(void)
{
    uint32_t released_ms = 0;
    TickType_t press_start = 0;
    bool timing = false;

    for (;;) {
        if (power_key_is_pressed()) {
            if (!timing) {
                timing = true;
                press_start = xTaskGetTickCount();
                LOGI("PB4 press detected; long-press timing started");
            }
            released_ms = 0;
        } else if (timing) {
            released_ms += POWER_KEY_POLL_MS;
        }

        if (timing &&
            (xTaskGetTickCount() - press_start) >=
                pdMS_TO_TICKS(POWER_KEY_HOLD_MS)) {
            return;
        }

        if (timing && released_ms >= POWER_KEY_RELEASE_FILTER_MS) {
            LOGI("PB4 released before 3 seconds; timing reset, hold again");
            released_ms = 0;
            timing = false;
        }

        vTaskDelay(pdMS_TO_TICKS(POWER_KEY_POLL_MS));
    }
}

int main(int argc, char **argv)
{
    const pmu_rstsrc_t reset_cause = HAL_PMU_GetSysResetCause();
    const bool latch_was_on = power_latch_was_on();

    (void)argc;
    (void)argv;

    power_key_input_configure();
    LOGI("Reset cause: %s (%u); retained PB3 latch: %s",
         reset_cause_name(reset_cause), (unsigned int)reset_cause,
         latch_was_on ? "high" : "low");

    if (latch_was_on) {
        /* AON IOMUX survives CP/CMN software reset, including OTA reboot. */
        power_latch_set(true);
        LOGI("PB3 latch restored high: power kept across reset");
    } else {
        /* Also covers a residual-voltage restart after intentional shutdown. */
        power_latch_set(false);
        LOGI("Hold PB4 low for 3 seconds to power on");

        wait_for_long_press();
        power_latch_set(true);
        LOGI("PB3 forced high: power on latched");
    }

    /* The same physical press must not immediately count toward shutdown. */
    LOGI("Release PB4 to arm power off");
    wait_for_key_release();
    LOGI("Hold PB4 low for 3 seconds to power off");

    wait_for_long_press();
    LOGI("Power-off long press detected");
    vTaskDelay(pdMS_TO_TICKS(POWER_OFF_LOG_DELAY_MS));
    power_latch_set(false);
    LOGI("PB3 forced low; release PB4 to cut power");

    wait_for_key_release();
    LOGI("PB4 released; waiting for power loss");

    for (;;) {
        vTaskDelay(portMAX_DELAY);
    }
}
