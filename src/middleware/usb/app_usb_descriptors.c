/*
 * Copyright (c) 2024, LISTENAI
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * USB descriptors for CherryUSB.
 * Keep TinyUSB-era behavior:
 *   - CONFIG_DISK_DRIVER_SDMMC=n : ADB + CDC
 *   - CONFIG_DISK_DRIVER_SDMMC=y : runtime switch by AON MSC handoff flag
 */

#include "usbd_core.h"
#include "usb_cdc.h"
#include "usbd_adb.h"
#include "usb_msc.h"

#include <string.h>

/* ------------------------------------------------------------------ */
/* Endpoint addresses                                                  */
/* ------------------------------------------------------------------ */
#define ADB_IN_EP  0x81
#define ADB_OUT_EP 0x02

#define CDC_INT_EP 0x85
#define CDC_IN_EP  0x83
#define CDC_OUT_EP 0x04

#define MSC_IN_EP  0x83
#define MSC_OUT_EP 0x04


/* ------------------------------------------------------------------ */
/* Max packet size                                                     */
/* ------------------------------------------------------------------ */
#ifdef CONFIG_USB_HS
#  define EP_BULK_MPS 512
#else
#  define EP_BULK_MPS 64
#endif

#define USBD_VID 0x0483

#define ADB_DESC_SIZE 23
#define CDC_DESC_SIZE CDC_ACM_DESCRIPTOR_LEN
#define MSC_DESC_SIZE MSC_DESCRIPTOR_LEN

/* ------------------------------------------------------------------ */
/* Legacy descriptor sets                                              */
/* ------------------------------------------------------------------ */
#ifdef CONFIG_DISK_DRIVER_SDMMC
extern bool app_usb_runtime_msc_only(void);

/* ADB + CDC: keep historical PID and class fields. */
enum {
    ITF_ADB = 0,
    ITF_CDC_CTRL,
    ITF_CDC_DATA,
    ITF_ADB_CDC_TOTAL,
};

#define ITF_MSC 0

#define USB_CONFIG_SIZE_ADB_CDC (9 + ADB_DESC_SIZE + CDC_DESC_SIZE)
#define USB_CONFIG_SIZE_MSC     (9 + MSC_DESC_SIZE)

static const uint8_t device_descriptor_adb_cdc[] = {
    USB_DEVICE_DESCRIPTOR_INIT(USB_2_0,
                               0x00, 0x00, 0x00,
                               USBD_VID, 0x0adb,
                               0x0100,
                               0x01)
};

static const uint8_t device_descriptor_msc[] = {
    USB_DEVICE_DESCRIPTOR_INIT(USB_2_0,
                               0x08, 0xff, 0x00,
                               USBD_VID, 0x4001,
                               0x0100,
                               0x01)
};

static const uint8_t config_descriptor_adb_cdc[] = {
    USB_CONFIG_DESCRIPTOR_INIT(USB_CONFIG_SIZE_ADB_CDC,
                               ITF_ADB_CDC_TOTAL,
                               0x01,
                               USB_CONFIG_BUS_POWERED,
                               100),
    ADB_DESCRIPTOR_INIT(ITF_ADB, ADB_IN_EP, ADB_OUT_EP, EP_BULK_MPS),
    CDC_ACM_DESCRIPTOR_INIT(ITF_CDC_CTRL, CDC_INT_EP, CDC_OUT_EP, CDC_IN_EP,
                            EP_BULK_MPS, 0x06),
};

static const uint8_t config_descriptor_msc[] = {
    USB_CONFIG_DESCRIPTOR_INIT(USB_CONFIG_SIZE_MSC,
                               0x01,
                               0x01,
                               USB_CONFIG_BUS_POWERED,
                               100),
    MSC_DESCRIPTOR_INIT(ITF_MSC, MSC_OUT_EP, MSC_IN_EP, EP_BULK_MPS, 0x00),
};

static const uint8_t device_quality_descriptor_adb_cdc[] = {
    USB_DEVICE_QUALIFIER_DESCRIPTOR_INIT(USB_2_0, 0x00, 0x00, 0x00, 0x01),
};

static const uint8_t device_quality_descriptor_msc[] = {
    USB_DEVICE_QUALIFIER_DESCRIPTOR_INIT(USB_2_0, 0x08, 0xff, 0x00, 0x01),
};

#else

/* No SDMMC -> always ADB + CDC. */
enum {
    ITF_ADB = 0,
    ITF_CDC_CTRL,
    ITF_CDC_DATA,
    ITF_ADB_CDC_TOTAL,
};

#define USB_CONFIG_SIZE_ADB_CDC (9 + ADB_DESC_SIZE + CDC_DESC_SIZE)

static const uint8_t device_descriptor_adb_cdc[] = {
    USB_DEVICE_DESCRIPTOR_INIT(USB_2_0,
                               0x00, 0x00, 0x00,
                               USBD_VID, 0x0adb,
                               0x0100,
                               0x01)
};

static const uint8_t config_descriptor_adb_cdc[] = {
    USB_CONFIG_DESCRIPTOR_INIT(USB_CONFIG_SIZE_ADB_CDC,
                               ITF_ADB_CDC_TOTAL,
                               0x01,
                               USB_CONFIG_BUS_POWERED,
                               100),
    ADB_DESCRIPTOR_INIT(ITF_ADB, ADB_IN_EP, ADB_OUT_EP, EP_BULK_MPS),
    CDC_ACM_DESCRIPTOR_INIT(ITF_CDC_CTRL, CDC_INT_EP, CDC_OUT_EP, CDC_IN_EP,
                            EP_BULK_MPS, 0x06),
};

static const uint8_t device_quality_descriptor_adb_cdc[] = {
    USB_DEVICE_QUALIFIER_DESCRIPTOR_INIT(USB_2_0, 0x00, 0x00, 0x00, 0x01),
};

#endif

/* ------------------------------------------------------------------ */
/* String descriptors                                                  */
/* ------------------------------------------------------------------ */
static const char *string_descriptors[] = {
    (const char[]){ 0x09, 0x04 },
    "ListenAi",
    "VoiceAssistant",
    NULL,
    "ADB Interface",
    "Audio Interface",
    "CDC Audio Stream",
};

#define STRING_DESC_COUNT (sizeof(string_descriptors) / sizeof(string_descriptors[0]))

static char serial_str[17];

static const char *build_serial_string(void)
{
    volatile uint32_t *id_lo = (volatile uint32_t *)0x48600208;
    volatile uint32_t *id_hi = (volatile uint32_t *)0x4860020c;
    uint8_t chip_id[8];

    memcpy(chip_id, (const void *)id_lo, 4);
    memcpy(chip_id + 4, (const void *)id_hi, 4);

    const char hex[] = "0123456789ABCDEF";
    for (int i = 0; i < 8; i++) {
        serial_str[i * 2] = hex[chip_id[i] >> 4];
        serial_str[i * 2 + 1] = hex[chip_id[i] & 0x0f];
    }
    serial_str[16] = '\0';

    return serial_str;
}

/* ------------------------------------------------------------------ */
/* Descriptor callbacks                                                */
/* ------------------------------------------------------------------ */
static const uint8_t *device_descriptor_callback(uint8_t speed)
{
    (void)speed;
#ifdef CONFIG_DISK_DRIVER_SDMMC
    if (app_usb_runtime_msc_only()) {
        return device_descriptor_msc;
    }
#endif
    return device_descriptor_adb_cdc;
}

static const uint8_t *config_descriptor_callback(uint8_t speed)
{
    (void)speed;
#ifdef CONFIG_DISK_DRIVER_SDMMC
    if (app_usb_runtime_msc_only()) {
        return config_descriptor_msc;
    }
#endif
    return config_descriptor_adb_cdc;
}

static const uint8_t *device_quality_descriptor_callback(uint8_t speed)
{
    (void)speed;
#ifdef CONFIG_DISK_DRIVER_SDMMC
    if (app_usb_runtime_msc_only()) {
        return device_quality_descriptor_msc;
    }
#endif
    return device_quality_descriptor_adb_cdc;
}

static const char *string_descriptor_callback(uint8_t speed, uint8_t index)
{
    (void)speed;

    if (index == 3) {
        return build_serial_string();
    }

    if (index >= STRING_DESC_COUNT) {
        return NULL;
    }

    return string_descriptors[index];
}

const struct usb_descriptor app_usb_descriptor = {
    .device_descriptor_callback = device_descriptor_callback,
    .config_descriptor_callback = config_descriptor_callback,
    .device_quality_descriptor_callback = device_quality_descriptor_callback,
    .string_descriptor_callback = string_descriptor_callback,
};

/* ------------------------------------------------------------------ */
/* Endpoint addresses exported for class modules                       */
/* ------------------------------------------------------------------ */
const uint8_t g_adb_in_ep = ADB_IN_EP;
const uint8_t g_adb_out_ep = ADB_OUT_EP;
const uint8_t g_cdc_int_ep = CDC_INT_EP;
const uint8_t g_cdc_in_ep = CDC_IN_EP;
const uint8_t g_cdc_out_ep = CDC_OUT_EP;
const uint8_t g_msc_in_ep = MSC_IN_EP;
const uint8_t g_msc_out_ep = MSC_OUT_EP;
