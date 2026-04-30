#include "boot_power_guard.h"

#ifdef CONFIG_BOOT_POWER_GUARD

#include <stdint.h>
#include <stdbool.h>

#include "chip.h"
#include "ClockManager.h"
#include "IOMuxManager.h"
#include "PowerManager.h"

#include "boot_config.h"

#define __boot_ramcode__ __attribute__((section(".boot_f.ramcode")))

extern volatile uint32_t SystemCoreClock;
extern int boot_watchdog_feed(void);

__boot_ramcode__ static GPIO_RegDef *gpio_regs_for(int port)
{
    if (port == CSK_IOMUX_PAD_A) {
        __HAL_CRM_GPIO0_CLK_ENABLE();
        return IP_GPIOA;
    }
    __HAL_CRM_GPIO1_CLK_ENABLE();
    return IP_GPIOB;
}

__boot_ramcode__ static void iomux_to_gpio(int port, int pin)
{
    volatile uint32_t *cmn_reg;
    volatile uint32_t *aon_reg = NULL;

    if (port == CSK_IOMUX_PAD_A) {
        cmn_reg = (volatile uint32_t *)&IP_CMN_IOMUX->REG_PAD_GPIOA_00.all + pin;
    } else {
        aon_reg = (volatile uint32_t *)&IP_AON_IOMUX->REG_PAD_AON_GPIOB_00.all + pin;
        cmn_reg = (volatile uint32_t *)&IP_CMN_IOMUX->REG_PAD_GPIOB_00.all + pin;
    }

    if (aon_reg != NULL) {
        *aon_reg = (*aon_reg & ~0x1fu) | (CSK_AON_IOMUX_FUNC_NORMAL & 0x1fu);
    }
    *cmn_reg = (*cmn_reg & ~0x1fu) | (CSK_IOMUX_FUNC_DEFAULT & 0x1fu);
}

__boot_ramcode__ static int read_pin(int port, int pin)
{
    GPIO_RegDef *gpio = gpio_regs_for(port);
    iomux_to_gpio(port, pin);
    gpio->REG_CHANNELDIR.all &= ~(1u << pin);
    return (int)((gpio->REG_DATAIN.all >> pin) & 0x1u);
}

__boot_ramcode__ static void write_pin(int port, int pin, int level)
{
    GPIO_RegDef *gpio = gpio_regs_for(port);
    iomux_to_gpio(port, pin);
    if (level) {
        gpio->REG_DATAOUT.all |= (1u << pin);
    } else {
        gpio->REG_DATAOUT.all &= ~(1u << pin);
    }
    gpio->REG_CHANNELDIR.all |= (1u << pin);
}

__boot_ramcode__ static inline uint32_t read_mcycle(void)
{
    uint32_t v;
    __asm__ volatile("csrr %0, mcycle" : "=r"(v));
    return v;
}

__boot_ramcode__ static void busy_delay_ms(uint32_t ms)
{
    uint32_t cycles_per_ms = SystemCoreClock / 1000u;
    uint32_t target = ms * cycles_per_ms;
    uint32_t start = read_mcycle();
    while ((uint32_t)(read_mcycle() - start) < target) {
        /* spin */
    }
}

__boot_ramcode__ static bool key_pressed(void)
{
    int level = read_pin(CONFIG_BOOT_POWER_GUARD_KEY_PORT,
                         CONFIG_BOOT_POWER_GUARD_KEY_PIN);
    return level == CONFIG_BOOT_POWER_GUARD_KEY_LEVEL;
}

__boot_ramcode__ static bool usb_plugged(void)
{
    int level = read_pin(CONFIG_BOOT_POWER_GUARD_USB_PORT,
                         CONFIG_BOOT_POWER_GUARD_USB_PIN);
    return level == CONFIG_BOOT_POWER_GUARD_USB_LEVEL;
}

__boot_ramcode__ static void latch_set(int on)
{
    int level = on ? CONFIG_BOOT_POWER_GUARD_LATCH_ACTIVE_LEVEL
                   : !CONFIG_BOOT_POWER_GUARD_LATCH_ACTIVE_LEVEL;
    write_pin(CONFIG_BOOT_POWER_GUARD_LATCH_PORT,
              CONFIG_BOOT_POWER_GUARD_LATCH_PIN, level);
}

__boot_ramcode__ static void wait_pb_long_press(void)
{
    while (1) {
        if (key_pressed()) {
            uint32_t elapsed = 0;
            bool released = false;

            while (elapsed < CONFIG_BOOT_POWER_GUARD_HOLD_TIME_MS) {
                if (!key_pressed()) {
                    released = true;
                    break;
                }
                boot_watchdog_feed();
                busy_delay_ms(CONFIG_BOOT_POWER_GUARD_SAMPLE_INTERVAL_MS);
                elapsed += CONFIG_BOOT_POWER_GUARD_SAMPLE_INTERVAL_MS;
            }

            if (!released) {
                latch_set(1);
                return;
            }
        }

        boot_watchdog_feed();
        busy_delay_ms(CONFIG_BOOT_POWER_GUARD_SAMPLE_INTERVAL_MS);
    }
}

__boot_ramcode__ void boot_power_guard_run(uint32_t sysrst_status, uint32_t *boot_info_raw)
{
    bool is_cold = (sysrst_status & (1u << PMU_RST_POR)) != 0u;

    if (!is_cold) {
        if (boot_info_raw != NULL) {
            union {
                struct boot_info info;
                uint32_t raw;
            } bits = {.raw = *boot_info_raw};

            if (bits.info.shutdown_req != 0u) {
                bits.info.shutdown_req = 0u;
                *boot_info_raw = bits.raw;

                latch_set(0);
                boot_watchdog_feed();
                wait_pb_long_press();
                return;
            }
        }

        /* 保险拉高，防软复位瞬间 GPIO 回到 input */
        latch_set(1);
        boot_watchdog_feed();
        return;
    }

    /* PB+USB 组合直接判 recovery，避开后续 boot_gpio_check 的采样竞态 */
    if (key_pressed() && usb_plugged()) {
        if (boot_info_raw != NULL) {
            union {
                struct boot_info info;
                uint32_t raw;
            } bits = {.raw = *boot_info_raw};

            if (bits.info.recover_reason == RECOVER_REASON_NONE) {
                bits.info.recover_reason = RECOVER_REASON_HARD_REQ;
                *boot_info_raw = bits.raw;
            }
        }
        latch_set(1);
        boot_watchdog_feed();
        return;
    }

    wait_pb_long_press();
}

#endif /* CONFIG_BOOT_POWER_GUARD */
