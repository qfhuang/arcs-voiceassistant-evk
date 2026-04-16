#ifndef __ADB_DEVICE_H__
#define __ADB_DEVICE_H__

#include <stdbool.h>
#include <stdint.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "usbd_core.h"

#ifndef TUD_OPT_HIGH_SPEED
#define TUD_OPT_HIGH_SPEED 1
#endif

#define ADB_BUFFER_SIZE (1024 * 5)
#ifdef CONFIG_USB_HS
#define ADB_EP_BUFSIZE 512
#else
#define ADB_EP_BUFSIZE 64
#endif

struct usbd_interface *adb_dev_init_intf(uint8_t busid,
                                         struct usbd_interface *intf,
                                         uint8_t in_ep, uint8_t out_ep);

void adb_dev_init(void);
bool adb_dev_deinit(void);
void adb_dev_reset(uint8_t rhport);

void adb_dev_recv_cb_set(void (*cb)(uint8_t *, uint32_t));
bool adb_dev_send(uint8_t *buf, uint32_t len);

#endif
