#include "sys/reboot.h"

#include "PowerManager.h"
#include "arcs_ap.h"

void sys_arch_reboot(int type)
{
    switch (type) {
    case SYS_REBOOT_SOFT:
        __HAL_PMU_WholeChip_RST_ENABLE();
        break;
    case SYS_REBOOT_HARD:
    default:
        sys_platform_sw_full_reset();
        break;
    }
}
