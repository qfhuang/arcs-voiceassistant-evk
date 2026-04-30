/*
 * Copyright (c) 2024, LISTENAI
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * CherryUSB configuration for LS566X (ARCS platform).
 * All defines use #ifndef guards so Kconfig-generated values
 * in autoconf.h take precedence.
 */
#ifndef CHERRYUSB_CONFIG_H
#define CHERRYUSB_CONFIG_H

#define CONFIG_USB_PRINTF(...) printf(__VA_ARGS__)

#ifndef CONFIG_USB_DBG_LEVEL
#define CONFIG_USB_DBG_LEVEL USB_DBG_WARNING
#endif

#define CONFIG_USB_PRINTF_COLOR_ENABLE

#ifndef CONFIG_USB_ALIGN_SIZE
#ifdef CONFIG_DCACHE_ENABLE
#define CONFIG_USB_DCACHE_ENABLE
#define CONFIG_USB_ALIGN_SIZE 32
#else
#define CONFIG_USB_ALIGN_SIZE 4
#endif
#endif

/* USB DMA buffers must be in non-cached SRAM.
 * PSRAM on LS566X is cached; using it for DMA buffers causes cache coherency issues.
 * .fast.bss is the SRAM fast-BSS section (same as CherryUSB's own default). */
#define USB_NOCACHE_RAM_SECTION __attribute__((section(".fast.bss")))

/* ================= USB Device Stack ================ */

#ifndef CONFIG_USBDEV_REQUEST_BUFFER_LEN
#define CONFIG_USBDEV_REQUEST_BUFFER_LEN 512
#endif

#ifndef CONFIG_USBDEV_EPX_BUFFER_MINLEN
#define CONFIG_USBDEV_EPX_BUFFER_MINLEN 64
#endif

#define CONFIG_USBDEV_EP0_INDATA_NO_COPY
#define CONFIG_USBDEV_ADVANCE_DESC

#define CONFIG_USBDEV_MSC_MAX_LUN 1

#ifndef CONFIG_USBDEV_MSC_MAX_BUFSIZE
#define CONFIG_USBDEV_MSC_MAX_BUFSIZE 512
#endif

#define CONFIG_USBDEV_MSC_MANUFACTURER_STRING "ListenAI"
#define CONFIG_USBDEV_MSC_PRODUCT_STRING "ARCS"
#define CONFIG_USBDEV_MSC_VERSION_STRING "0.01"

/* MSC I/O handled in a dedicated thread */
#define CONFIG_USBDEV_MSC_THREAD
#ifdef CONFIG_USBDEV_MSC_THREAD
#define CONFIG_USBDEV_MSC_PRIO      4
#define CONFIG_USBDEV_MSC_STACKSIZE 2048
#endif

/* ================ USB Device Port ================*/
#define CONFIG_USBDEV_MAX_BUS  1
#define CONFIG_USBDEV_EP_NUM   8
#define CONFIG_USB_MUSB_EP_NUM 8

/* LS566X always operates in High-Speed mode */
#define CONFIG_USB_HS

/* ================ USB Host Stack Configuration ================== */

#ifndef CONFIG_USBHOST_MAX_RHPORTS
#define CONFIG_USBHOST_MAX_RHPORTS          1
#endif

#ifndef CONFIG_USBHOST_MAX_EXTHUBS
#define CONFIG_USBHOST_MAX_EXTHUBS          8
#endif

#ifndef CONFIG_USBHOST_MAX_EHPORTS
#define CONFIG_USBHOST_MAX_EHPORTS          10
#endif

#ifndef CONFIG_USBHOST_MAX_INTERFACES
#define CONFIG_USBHOST_MAX_INTERFACES       8
#endif

#ifndef CONFIG_USBHOST_MAX_INTF_ALTSETTINGS
#define CONFIG_USBHOST_MAX_INTF_ALTSETTINGS 2
#endif

#ifndef CONFIG_USBHOST_MAX_ENDPOINTS
#define CONFIG_USBHOST_MAX_ENDPOINTS        6
#endif

#ifndef CONFIG_USBHOST_MAX_SERIAL_CLASS
#define CONFIG_USBHOST_MAX_SERIAL_CLASS     4
#endif

#ifndef CONFIG_USBHOST_MAX_HID_CLASS
#define CONFIG_USBHOST_MAX_HID_CLASS        1
#endif

#ifndef CONFIG_USBHOST_MAX_MSC_CLASS
#define CONFIG_USBHOST_MAX_MSC_CLASS        1
#endif

#ifndef CONFIG_USBHOST_MAX_AUDIO_CLASS
#define CONFIG_USBHOST_MAX_AUDIO_CLASS      1
#endif

#ifndef CONFIG_USBHOST_MAX_VIDEO_CLASS
#define CONFIG_USBHOST_MAX_VIDEO_CLASS      1
#endif

#ifndef CONFIG_USBHOST_DEV_NAMELEN
#define CONFIG_USBHOST_DEV_NAMELEN          16
#endif

#ifndef CONFIG_USBHOST_PSC_PRIO
#define CONFIG_USBHOST_PSC_PRIO             0
#endif

#ifndef CONFIG_USBHOST_PSC_STACKSIZE
#define CONFIG_USBHOST_PSC_STACKSIZE        2048
#endif

#ifndef CONFIG_USBHOST_NET_RX_STACKSIZE
#define CONFIG_USBHOST_NET_RX_STACKSIZE     4096
#endif

#define CONFIG_USBHOST_GET_STRING_DESC

#ifndef CONFIG_USBHOST_REQUEST_BUFFER_LEN
#define CONFIG_USBHOST_REQUEST_BUFFER_LEN   512
#endif

#ifndef CONFIG_USBHOST_CONTROL_TRANSFER_TIMEOUT
#define CONFIG_USBHOST_CONTROL_TRANSFER_TIMEOUT 500
#endif

/* ================ USB Host Port Configuration ================== */

#ifndef CONFIG_USBHOST_MAX_BUS
#define CONFIG_USBHOST_MAX_BUS              1
#endif

#define CONFIG_USB_MUSB_PIPE_NUM            8

#endif /* CHERRYUSB_CONFIG_H */
