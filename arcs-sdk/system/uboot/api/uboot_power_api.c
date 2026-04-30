#include "uboot_power_api.h"

#include "../src/boot_config.h"

#ifndef UBOOT_POWER_API_HOST_TEST
#include "arcs_ap.h"
#endif

extern void sys_platform_sw_full_reset(void);

__attribute__((weak)) volatile uint32_t *uboot_power_api_boot_info_reg(void)
{
#ifdef UBOOT_POWER_API_HOST_TEST
    return NULL;
#else
    return &IP_AON_CTRL->REG_AON_DIG_RSVD4.all;
#endif
}

void uboot_shutdown_request(void)
{
    volatile uint32_t *boot_info_raw = uboot_power_api_boot_info_reg();

    if (boot_info_raw != NULL) {
        union {
            struct boot_info info;
            uint32_t raw;
        } bits = {.raw = *boot_info_raw};

        bits.info.shutdown_req = 1;
        *boot_info_raw = bits.raw;
    }

    sys_platform_sw_full_reset();

    while (1) {
        __asm__ volatile("wfi");
    }
}
