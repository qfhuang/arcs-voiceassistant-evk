/*
 * Copyright (c) 2026, LISTENAI
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef APP_USB_H
#define APP_USB_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

int user_usb_start(void);

bool app_usb_msc_enabled(void);
int app_usb_set_msc_enabled(bool enabled);
bool app_usb_msc_boot_handoff_enabled(void);
bool app_usb_runtime_msc_only(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_USB_H */
