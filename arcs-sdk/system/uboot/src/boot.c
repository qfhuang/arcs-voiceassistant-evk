#include <stddef.h>
#include <stdint.h>

#include "boot_config.h"
#include "boot_default_app.h"
#include "boot_reset_cause.h"
#include "boot_stage_gate.h"
#include "chip.h"
#include "ClockManager.h"
#include "clock_config.h"
#include "Driver_WDT.h"

#define __boot_text__    __attribute__((section(".boot.text")))
#define __boot_ramcode__ __attribute__((section(".boot_f.ramcode")))
#define __noreturn__     __attribute__((noreturn))

#define FALLBACK_DEFAULT_ECLIC_BASE    0x0C000000UL
#define FALLBACK_DEFAULT_SYSTIMER_BASE 0x02000000UL

extern volatile uint32_t SystemCoreClock;
extern volatile IRegion_Info_Type SystemIRegionInfo;

static uint32_t boot_rand_state = 0xACE1U;

__boot_text__ void irq_default_handler(void)
{
}

__boot_ramcode__ static int boot_rand(void)
{
    boot_rand_state ^= boot_rand_state << 13;
    boot_rand_state ^= boot_rand_state >> 17;
    boot_rand_state ^= boot_rand_state << 5;
    return (int)(boot_rand_state & 0x7FFFFFFFU);
}

__boot_ramcode__ void *memset(void *dst, int value, size_t len)
{
    uint8_t *ptr = (uint8_t *)dst;

    while (len--) {
        *ptr++ = (uint8_t)value;
    }

    return dst;
}

__boot_ramcode__ void *memcpy(void *dst, const void *src, size_t len)
{
    uint8_t *out = (uint8_t *)dst;
    const uint8_t *in = (const uint8_t *)src;

    while (len--) {
        *out++ = *in++;
    }

    return dst;
}

__boot_ramcode__ int memcmp(const void *lhs, const void *rhs, size_t len)
{
    const uint8_t *left = (const uint8_t *)lhs;
    const uint8_t *right = (const uint8_t *)rhs;

    while (len--) {
        if (*left != *right) {
            return *left - *right;
        }
        left++;
        right++;
    }

    return 0;
}

__boot_ramcode__ static void boot_get_iregion_info(volatile IRegion_Info_Type *iregion)
{
    unsigned long mcfg_info;

    if (iregion == NULL) {
        return;
    }

    mcfg_info = __RV_CSR_READ(CSR_MCFG_INFO);
    if (mcfg_info & MCFG_INFO_IREGION_EXIST) {
        iregion->iregion_base = (__RV_CSR_READ(CSR_MIRGB_INFO) >> 10) << 10;
        iregion->eclic_base = iregion->iregion_base + IREGION_ECLIC_OFS;
        iregion->systimer_base = iregion->iregion_base + IREGION_TIMER_OFS;
        iregion->smp_base = iregion->iregion_base + IREGION_SMP_OFS;
        iregion->idu_base = iregion->iregion_base + IREGION_IDU_OFS;
        return;
    }

    iregion->eclic_base = FALLBACK_DEFAULT_ECLIC_BASE;
    iregion->systimer_base = FALLBACK_DEFAULT_SYSTIMER_BASE;
}

__boot_ramcode__ static void boot_prepare_handoff(void)
{
    DisableDCache();
    DisableICache();
    MInvalDCache();
    __FENCE_I();
    __RWMB();
}

__boot_ramcode__ static void boot_jump_to_cp(uint32_t addr)
{
    __asm__ volatile("la sp, __StackTop\n\t" : : : "memory");
    __RV_CSR_CLEAR(CSR_MSTATUS, MSTATUS_MIE);
    boot_prepare_handoff();
    IP_CMN_SYS->REG_N300_CP_RST_ADDR.all = addr;
    IP_SYSCTRL->REG_SW_RESET_CP1.bit.CMNSW2CP_RST_EN = 1;
    IP_SYSCTRL->REG_SW_RESET_CP0.all = 0xCAFE000A;

    while (1) {
        __asm__ volatile("wfi");
    }
}

__boot_ramcode__ static void boot_reset_route_init(void)
{
    IP_AP_CFG->REG_SW_RESET.bit.APWDT2APSOC_RST_EN = 1;
    IP_AP_CFG->REG_SW_RESET.bit.APWDT2AP_RST_EN = 1;

    IP_SYSCTRL->REG_SW_RESET_CP1.bit.AP2SOC_RST_CMN_EN = 1;
    IP_SYSCTRL->REG_SW_RESET_CP1.bit.CMNWDT2CMN_RST_EN = 1;
    IP_SYSCTRL->REG_SW_RESET_CP1.bit.CMNWDT2CP_RST_EN = 1;
    IP_SYSCTRL->REG_SW_RESET_CP1.bit.CMNWDT2AP_RST_EN = 1;
}

#ifdef CONFIG_BOOT_WDT
__boot_ramcode__ static void boot_ap_wdt_start(void)
{
    uint8_t clk_src = hal_driver_wdt_clk_src_32k;
    uint8_t int_time = hal_driver_wdt_int_time_17;
    uint8_t rst_time = hal_driver_wdt_rst_time_14;
    uint32_t cfg = 0;
    WDT_RegDef *wdt_hw = (WDT_RegDef *)IP_AP_WDT;

    cfg = __RV_INSERT_FIELD(cfg, WDT_CTRL_CLKSEL_Msk, clk_src);
    cfg = __RV_INSERT_FIELD(cfg, WDT_CTRL_INTTIME_Msk, int_time);
    cfg = __RV_INSERT_FIELD(cfg, WDT_CTRL_RSTTIME_Msk, rst_time);
    cfg = __RV_INSERT_FIELD(cfg, WDT_CTRL_RSTEN_Msk, 0x1);
    cfg = __RV_INSERT_FIELD(cfg, WDT_CTRL_INTEN_Msk, 0x1);
    cfg = __RV_INSERT_FIELD(cfg, WDT_CTRL_EN_Msk, 0x1);

    wdt_hw->REG_WREN.all = 0x5AA5;
    wdt_hw->REG_CTRL.all = cfg;
}

__boot_ramcode__ static void boot_ap_wdt_stop(void)
{
    WDT_RegDef *wdt_hw = (WDT_RegDef *)IP_AP_WDT;

    wdt_hw->REG_WREN.all = 0x5AA5;
    wdt_hw->REG_CTRL.bit.EN = 0;
}
#endif

__boot_text__ __noreturn__ void boot_f(void)
{
    extern void scatload_boot_f(void);
    extern int32_t PSRAM_Initialize(uint32_t *read_delay, uint32_t *write_delay, uint8_t search);
#ifdef CONFIG_BOOT_SECOND_STAGE
    extern void boot_s(void);
#endif

    __RV_CSR_CLEAR(CSR_MSTATUS, MSTATUS_MIE);
    scatload_boot_f();

    IP_GPIOA->REG_INTREN.all = 0;
    IP_GPIOB->REG_INTREN.all = 0;

    SystemCoreClock = 240000000;
    boot_get_iregion_info(&SystemIRegionInfo);

#ifdef CONFIG_BOOT_EARLY_CLOCK_INIT
    BootClock_Init();
    SystemCoreClock = CRM_GetSrcFreq(CRM_IpSrcCoreClk);
    __FENCE_I();
#endif

#ifdef CONFIG_BOOT_EARLY_PSRAM_INIT
    {
        uint32_t rdly = 18;
        uint32_t wdly = 22;

        if (PSRAM_Initialize(&rdly, &wdly, 1) != 0) {
            __builtin_trap();
        }
    }
#endif

    boot_reset_route_init();

#ifdef CONFIG_BOOT_SECOND_STAGE
    {
        uint32_t *boot_info_raw = (uint32_t *)&IP_AON_CTRL->REG_AON_DIG_RSVD4.all;
        const struct boot_config *boot_cfg = boot_config_load_valid(NULL);
        uint32_t sysrst_status = IP_AON_CTRL->REG_SYSRST_STATUS.all;

        boot_reset_cause_apply(boot_info_raw, sysrst_status);
        boot_default_app_prepare_recovery(boot_info_raw, boot_default_app_is_valid());

        if (boot_stage_gate_should_enter_second_stage(boot_info_raw, boot_cfg)) {
#ifdef CONFIG_BOOT_WDT
            boot_ap_wdt_stop();
#endif
            boot_prepare_handoff();
            boot_s();
        }
    }
#endif

#ifdef CONFIG_BOOT_WDT
    boot_ap_wdt_start();
#endif

#if CONFIG_BOOT_APP_CORE_CP
    boot_jump_to_cp(boot_default_app_addr_get());
#else
    boot_prepare_handoff();
    ((void (*)(void))boot_default_app_addr_get())();
#endif

    while (1) {
        __asm__ volatile("wfi");
    }
}
