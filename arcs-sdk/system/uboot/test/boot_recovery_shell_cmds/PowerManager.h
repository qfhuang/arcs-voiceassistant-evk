#ifndef POWERMANAGER_H
#define POWERMANAGER_H

#include "chip.h"

#define __HAL_PMU_WholeChip_RST_ENABLE()    \
do {                                        \
    IP_CMN_SYS->REG_SW_RESET_CP1.bit.CMNSW2AP_RST_EN = 0x1; \
    IP_CMN_SYS->REG_SW_RESET_CP1.bit.CMNSW2CP_RST_EN = 0x1; \
    IP_CMN_SYS->REG_SW_RESET_CP1.bit.CMNSW2CMN_RST_EN = 0x1; \
    IP_CMN_SYS->REG_SW_RESET_CP0.all = 0xCAFE000A; \
} while (0)

#endif
