#ifndef CHIP_H
#define CHIP_H

#include <stdint.h>

typedef struct {
    uint32_t all;
} chip_reg32_t;

typedef union {
    uint32_t all;
    struct {
        uint32_t CMNSW2CMN_RST_EN : 1;
        uint32_t CMNSW2CP_RST_EN : 1;
        uint32_t CMNSW2AP_RST_EN : 1;
    } bit;
} chip_reset_reg_t;

typedef struct {
    chip_reg32_t REG_AON_DIG_RSVD4;
} chip_aon_ctrl_t;

typedef struct {
    chip_reg32_t REG_PAD_AON_GPIOB_03;
} chip_aon_iomux_t;

typedef struct {
    chip_reset_reg_t REG_SW_RESET_CP1;
    chip_reg32_t REG_SW_RESET_CP0;
} chip_cmn_sys_t;

extern chip_aon_ctrl_t *IP_AON_CTRL;
extern chip_aon_iomux_t *IP_AON_IOMUX;
extern chip_cmn_sys_t *IP_CMN_SYS;

#define __COMPILER_BARRIER() do { } while (0)

#endif
