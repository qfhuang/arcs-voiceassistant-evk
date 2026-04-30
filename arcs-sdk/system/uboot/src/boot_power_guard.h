#ifndef __BOOT_POWER_GUARD_H__
#define __BOOT_POWER_GUARD_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#ifdef CONFIG_BOOT_POWER_GUARD

/* 在 boot_f 中尽早调用。sysrst_status = REG_SYSRST_STATUS 快照，
 * boot_info_raw = &REG_AON_DIG_RSVD4（可读写）。
 *
 * POR：PB+USB 组合直接写 recover_reason=HARD_REQ 进 recovery；
 *      否则自旋等 PB 长按，满足后 latch 返回。
 * 非 POR：shutdown_req=1 清标志 + 释放 latch + 进假关机自旋；
 *      其它保险拉高 latch 立即返回。*/
void boot_power_guard_run(uint32_t sysrst_status, uint32_t *boot_info_raw);

#else /* !CONFIG_BOOT_POWER_GUARD */

static inline void boot_power_guard_run(uint32_t sysrst_status, uint32_t *boot_info_raw)
{
    (void)sysrst_status;
    (void)boot_info_raw;
}

#endif /* CONFIG_BOOT_POWER_GUARD */

#ifdef __cplusplus
}
#endif

#endif /* __BOOT_POWER_GUARD_H__ */
