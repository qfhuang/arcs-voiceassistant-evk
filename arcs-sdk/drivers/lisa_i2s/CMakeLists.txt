# LISA I2S Driver
#
# Copyright (c) 2025, LISTENAI
# SPDX-License-Identifier: Apache-2.0

if(CONFIG_LISA_I2S_DEVICE)

listenai_library_named(lisa_i2s_device)

listenai_library_sources(
    lisa_i2s_arcs.c     # ARCS 平台适配层
)

listenai_include_directories(.)

endif() # CONFIG_LISA_I2S_DEVICE
