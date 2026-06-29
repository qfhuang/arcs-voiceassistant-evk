#include <stdint.h>

#include "ClockManager.h"
#include "Driver_GPIO.h"
#include "IOMuxManager.h"
#include "chip.h"
#include "sys_init.h"

#define POWER_LATCH_PORT CSK_IOMUX_PAD_B
#define POWER_LATCH_PIN  3u
#define POWER_LATCH_MASK (1u << POWER_LATCH_PIN)

static void power_latch_guard_hold(void)
{
    __HAL_CRM_GPIO1_CLK_ENABLE();

    GPIO_SetDir(GPIOB(), POWER_LATCH_MASK, CSK_GPIO_DIR_OUTPUT);
    GPIO_PinWrite(GPIOB(), POWER_LATCH_MASK, 1);

    AON_IOMuxManager_PinConfigure(POWER_LATCH_PORT, POWER_LATCH_PIN, CSK_AON_IOMUX_FUNC_NORMAL);
    IOMuxManager_PinForce(POWER_LATCH_PORT, POWER_LATCH_PIN, HAL_IOMUX_FORCE_OUT_HIGH);
    AON_IOMuxManager_PinForce(POWER_LATCH_PORT, POWER_LATCH_PIN, HAL_IOMUX_FORCE_OUT_HIGH);

    IP_AON_IOMUX->REG_PAD_AON_GPIOB_03.all &= ~(0b1111 << 21);
    IP_AON_IOMUX->REG_PAD_AON_GPIOB_03.all |= (0b1110 << 21);
    __COMPILER_BARRIER();
}

static int power_latch_guard_early_init(void)
{
    power_latch_guard_hold();
    return 0;
}

SYS_INIT(power_latch_guard_early_init, SYS_INIT_LEVEL_PRE_DEVICES_INIT, 0);
