#include "Driver_GPIO.h"
#include "IOMuxManager.h"
#include "chip.h"
#include "sys_init.h"

#define APP_POWER_LATCH_PIN_NUM       3
#define APP_POWER_LATCH_PIN_MASK      (1UL << APP_POWER_LATCH_PIN_NUM)
#define APP_POWER_LATCH_FORCE_MASK    (0xFUL << 21)
#define APP_POWER_LATCH_FORCE_HIGH    (0xEUL << 21)

static void app_power_latch_force_high(void)
{
    IP_AON_IOMUX->REG_PAD_AON_GPIOB_03.all &= ~APP_POWER_LATCH_FORCE_MASK;
    IP_AON_IOMUX->REG_PAD_AON_GPIOB_03.all |= APP_POWER_LATCH_FORCE_HIGH;
}

static void app_power_latch_gpio_high(void)
{
    GPIO_Initialize(GPIOB(), NULL, NULL);
    IOMuxManager_PinConfigure(CSK_IOMUX_PAD_B, APP_POWER_LATCH_PIN_NUM, CSK_IOMUX_FUNC_DEFAULT);
    GPIO_SetDir(GPIOB(), APP_POWER_LATCH_PIN_MASK, CSK_GPIO_DIR_OUTPUT);
    GPIO_PinWrite(GPIOB(), APP_POWER_LATCH_PIN_MASK, 1);
}

static int app_power_latch_early_init(void)
{
    /*
     * Customer board uses GPIOB_03 (B3_PWR_LOCK/PWM5) to keep the VBAT switch on.
     * Drive it high before normal device/application init so the power key can be released.
     */
    app_power_latch_force_high();
    return 0;
}

static int app_power_latch_application_init(void)
{
    app_power_latch_gpio_high();
    app_power_latch_force_high();
    return 0;
}

SYS_INIT(app_power_latch_early_init, SYS_INIT_LEVEL_PRE_DEVICES_INIT, 0);
SYS_INIT(app_power_latch_application_init, SYS_INIT_LEVEL_PRE_APPLICATION, 0);
