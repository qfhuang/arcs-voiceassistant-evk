/*
 * Copyright (c) 2025, LISTENAI
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file pinmux.c
 * @brief 引脚复用配置
 *
 * 本文件由 LISA Pinmux Tool 自动生成
 * 生成工具: https://tool.listenai.com/ls-pinmux-tool/
 *
 * 说明:
 * - 所有外设的 pinmux 函数都会生成，未配置的外设函数体为空
 * - 所有函数使用 weak 属性修饰，可在用户代码中重写
 * - 尽量避免手动修改该文件，建议统一使用工具生成
 */

#include "pinmux.h"
#include "IOMuxManager.h"

__attribute__((weak)) void lisa_adc_pinmux()
{
}

__attribute__((weak)) void lisa_capture_pinmux()
{
}

__attribute__((weak)) void lisa_dvp_pinmux()
{
}

__attribute__((weak)) void lisa_gpioa_pinmux()
{
}

__attribute__((weak)) void lisa_gpiob_pinmux()
{
    IOMuxManager_PinConfigure(CSK_IOMUX_PAD_B, PA_EN_PIN, 0);
}

__attribute__((weak)) void lisa_i2c0_pinmux()
{
}

__attribute__((weak)) void lisa_i2c1_pinmux()
{
}

__attribute__((weak)) void lisa_i2s0_pinmux()
{
}

__attribute__((weak)) void lisa_i2s1_pinmux()
{
}

__attribute__((weak)) void lisa_jtag_pinmux()
{
}

__attribute__((weak)) void lisa_pwm_pinmux()
{
}

__attribute__((weak)) void lisa_qspi_lcd_pinmux()
{
}

__attribute__((weak)) void lisa_sdio_pinmux()
{
}

__attribute__((weak)) void lisa_spi0_pinmux()
{
}

__attribute__((weak)) void lisa_spi1_pinmux()
{
}

__attribute__((weak)) void lisa_spi2_pinmux()
{
}

__attribute__((weak)) void lisa_uart0_pinmux()
{
    IOMuxManager_PinConfigure(CSK_IOMUX_PAD_A, SMELL_SENSOR_UART_RX_PIN, 2);
#if CONFIG_LISA_SHELL
    IOMuxManager_PinConfigure(CSK_IOMUX_PAD_A, SHELL_RX_PIN, 2);
#endif
    IOMuxManager_PinConfigure(CSK_IOMUX_PAD_A, LOG_TX_PIN, 2);
}

__attribute__((weak)) void lisa_uart1_pinmux()
{
    IOMuxManager_PinConfigure(CSK_IOMUX_PAD_A, ELEC_CONTROL_UART_RX_PIN, 3);
    IOMuxManager_PinConfigure(CSK_IOMUX_PAD_A, ELEC_CONTROL_UART_TX_PIN, 3);
}

__attribute__((weak)) void lisa_uart2_pinmux()
{
    IOMuxManager_PinConfigure(CSK_IOMUX_PAD_A, RADAR_UART_TX_PIN, 4);
    IOMuxManager_PinConfigure(CSK_IOMUX_PAD_A, RADAR_UART_RX_PIN, 4);
}

