/*
 * Copyright (c) 2024, LISTENAI
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * USB device initialization using CherryUSB.
 * MSC mode is controlled by a soft-reset-retained AON register flag:
 *   - flag set   -> MSC only
 *   - flag clear -> ADB + CDC
 */

#define LOG_TAG "app-usb"
#define TAG     "app-usb"

#include "lisa_log.h"
#include "log_print.h"
#include "app_usb.h"

#include "usbd_core.h"
#include "usbd_cdc_acm.h"
#include "usbd_msc.h"

#include "adb_device.h"
#include "adb.h"
#ifdef CONFIG_ADB_SYNC
#include "adb_sync.h"
#endif
#ifdef CONFIG_ADB_SHELL
#include "adb_shell.h"
#endif

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include "arcs_ap.h"        /* IP_AON_CTRL */
#include "arcs_ap_base.h"   /* USBC_BASE */

/* ------------------------------------------------------------------ */
/* Exported from app_usb_descriptors.c                                */
/* ------------------------------------------------------------------ */
extern const struct usb_descriptor app_usb_descriptor;
extern const uint8_t g_adb_in_ep, g_adb_out_ep;
extern const uint8_t g_cdc_int_ep, g_cdc_in_ep, g_cdc_out_ep;
extern const uint8_t g_msc_in_ep, g_msc_out_ep;

/* ------------------------------------------------------------------ */
/* Global bus ID (bus 0 for the single USB controller)                */
/* ------------------------------------------------------------------ */
uint8_t g_usb_busid = 0;
static bool g_runtime_msc_only = false;

/* ------------------------------------------------------------------ */
/* Interface objects                                                   */
/* ------------------------------------------------------------------ */
static struct usbd_interface adb_intf;
static struct usbd_interface cdc_intf0;
static struct usbd_interface cdc_intf1;
#ifdef CONFIG_DISK_DRIVER_SDMMC
static struct usbd_interface msc_intf;
#endif

/* ------------------------------------------------------------------ */
/* CDC endpoint objects (callbacks defined in app_usb_cdc.c)          */
/* ------------------------------------------------------------------ */
extern void app_usb_cdc_bulk_out_cb(uint8_t busid, uint8_t ep, uint32_t nbytes);
extern void app_usb_cdc_bulk_in_cb(uint8_t busid, uint8_t ep, uint32_t nbytes);

static struct usbd_endpoint cdc_ep_out = {
    .ep_addr = 0,
    .ep_cb   = app_usb_cdc_bulk_out_cb,
};
static struct usbd_endpoint cdc_ep_in = {
    .ep_addr = 0,
    .ep_cb   = app_usb_cdc_bulk_in_cb,
};

/* ------------------------------------------------------------------ */
/* USB event handler                                                   */
/* ------------------------------------------------------------------ */
extern void app_usb_cdc_on_configured(uint8_t busid);
extern void app_usb_cdc_on_reset(void);

static void usbd_event_handler(uint8_t busid, uint8_t event)
{
    switch (event) {
    case USBD_EVENT_RESET:
        LISA_LOGI(TAG, "USB reset");
        if (!g_runtime_msc_only) {
            app_usb_cdc_on_reset();
        }
        break;

    case USBD_EVENT_CONNECTED:
        LISA_LOGI(TAG, "USB connected");
        break;

    case USBD_EVENT_DISCONNECTED:
        LISA_LOGI(TAG, "USB disconnected");
        break;

    case USBD_EVENT_CONFIGURED:
        LISA_LOGI(TAG, "USB configured");
        if (!g_runtime_msc_only) {
            app_usb_cdc_on_configured(busid);
        }
        break;

    case USBD_EVENT_SUSPEND:
        LISA_LOGI(TAG, "USB suspended");
        break;

    case USBD_EVENT_RESUME:
        LISA_LOGI(TAG, "USB resumed");
        break;

    default:
        break;
    }
}

/* ------------------------------------------------------------------ */
/* MSC runtime switch                                                  */
/* ------------------------------------------------------------------ */
#ifdef CONFIG_DISK_DRIVER_SDMMC
#define APP_USB_MSC_BOOT_HANDOFF_MAGIC 0x4D534331U /* "MSC1" */

static void app_usb_msc_boot_handoff_set(bool enabled)
{
    IP_AON_CTRL->REG_AON_DIG_RSVD3.all = enabled ? APP_USB_MSC_BOOT_HANDOFF_MAGIC : 0U;
}

bool app_usb_msc_boot_handoff_enabled(void)
{
    return IP_AON_CTRL->REG_AON_DIG_RSVD3.all == APP_USB_MSC_BOOT_HANDOFF_MAGIC;
}

bool app_usb_msc_enabled(void)
{
    return app_usb_msc_boot_handoff_enabled();
}

int app_usb_set_msc_enabled(bool enabled)
{
    app_usb_msc_boot_handoff_set(enabled);
    LISA_LOGI(TAG, "Set MSC AON handoff to %d, reboot required to take effect", enabled);
    return 0;
}
#else
bool app_usb_msc_enabled(void)
{
    return false;
}

int app_usb_set_msc_enabled(bool enabled)
{
    (void)enabled;
    return -1;
}

bool app_usb_msc_boot_handoff_enabled(void)
{
    return false;
}
#endif

bool app_usb_runtime_msc_only(void)
{
    return g_runtime_msc_only;
}

/* ------------------------------------------------------------------ */
/* Interface registration helpers                                      */
/* ------------------------------------------------------------------ */
static void app_usb_register_adb_cdc_interfaces(void)
{
    /* Use raw ADB transport; adb.c owns full protocol stack. */
    usbd_add_interface(g_usb_busid,
                       adb_dev_init_intf(g_usb_busid, &adb_intf,
                                         g_adb_in_ep, g_adb_out_ep));

    /* CDC uses two interfaces (control + data). */
    usbd_add_interface(g_usb_busid, usbd_cdc_acm_init_intf(g_usb_busid, &cdc_intf0));
    usbd_add_interface(g_usb_busid, usbd_cdc_acm_init_intf(g_usb_busid, &cdc_intf1));

    cdc_ep_out.ep_addr = g_cdc_out_ep;
    cdc_ep_in.ep_addr  = g_cdc_in_ep;
    usbd_add_endpoint(g_usb_busid, &cdc_ep_out);
    usbd_add_endpoint(g_usb_busid, &cdc_ep_in);
}

#ifdef CONFIG_DISK_DRIVER_SDMMC
static void app_usb_register_msc_interface(void)
{
    usbd_add_interface(g_usb_busid,
                       usbd_msc_init_intf(g_usb_busid, &msc_intf,
                                          g_msc_out_ep, g_msc_in_ep));
}
#endif

/* ------------------------------------------------------------------ */
/* USB device initialization                                           */
/* ------------------------------------------------------------------ */
static void app_usb_device_init(void)
{
    usbd_desc_register(g_usb_busid, &app_usb_descriptor);

#ifdef CONFIG_DISK_DRIVER_SDMMC
    if (g_runtime_msc_only) {
        app_usb_register_msc_interface();
    } else {
        app_usb_register_adb_cdc_interfaces();
    }
#else
    app_usb_register_adb_cdc_interfaces();
#endif

    usbd_initialize(g_usb_busid, USBC_BASE, usbd_event_handler);
}

extern int app_usb_cdc_init(void);

/* ------------------------------------------------------------------ */
/* Public entry point (called from platform.c)                        */
/* ------------------------------------------------------------------ */
int user_usb_start(void)
{
    g_runtime_msc_only = app_usb_msc_enabled();

#ifdef CONFIG_DISK_DRIVER_SDMMC
    LISA_LOGI(TAG, "USB mode: %s", g_runtime_msc_only ? "MSC-only" : "ADB+CDC");
#else
    LISA_LOGI(TAG, "USB mode: ADB+CDC");
#endif

    app_usb_device_init();

#ifdef CONFIG_DISK_DRIVER_SDMMC
    if (!g_runtime_msc_only) {
#endif
        adb_init();
#ifdef CONFIG_ADB_SHELL
        adb_shell_init();
#endif
#ifdef CONFIG_ADB_SYNC
        adb_sync_init();
#endif
        app_usb_cdc_init();
#ifdef CONFIG_DISK_DRIVER_SDMMC
    }
#endif

    LISA_LOGI(TAG, "CherryUSB device stack started");
    return 0;
}
