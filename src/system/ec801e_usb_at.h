/*
 * Copyright (c) 2026, ListenAI
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef EC801E_USB_AT_H
#define EC801E_USB_AT_H

#include <stddef.h>
#include <stdint.h>

int ec801e_usb_prepare_for_ecm(void);
int ec801e_usb_at_query_text(const char *command, char *response, size_t response_size, uint32_t timeout_ms);

#endif
