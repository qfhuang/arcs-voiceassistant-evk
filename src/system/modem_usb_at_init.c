/*
 * Copyright (c) 2026, LISTENAI
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * USB AT modem initialization for EC801E.
 * Based on arcs-sdk/samples/network/modem/src/modem_backend_usb_at.c
 */

#define LOG_TAG "modem_usb_at"
#include <lisa_log.h>

#include <stdbool.h>
#include <stdio.h>

#include "ClockManager.h"
#include "arcs_ap.h"

#include "FreeRTOS.h"
#include "task.h"

#include "sys_init.h"
#include "usbh_core.h"
#include "usbh_serial.h"

#include "lisa_modem_module.h"
#include "transport/at_transport_usbh_serial.h"

#if defined(CONFIG_LISA_NET) && CONFIG_LISA_NET
#include "netdev.h"
#endif

#define EC801E_USB_VID              0x2c7c
#define EC801E_USB_PID_ECM          0x0903
#define EC801E_USB_AT_INTF_NUM      3
#define EC801E_USB_AT_MAX_TTYS      4
#define EC801E_USB_AT_SCAN_DELAY_MS 500
#define EC801E_USB_AT_POLL_INTERVAL 20
#define EC801E_USB_HOST_BUSID       0
#define EC801E_USB_HOST_BASE        0x41000000UL

static bool s_usb_host_initialized;
static volatile uint8_t s_modem_usb_speed;
static volatile uint8_t s_modem_usb_busid;
static volatile uint8_t s_modem_usb_hub_index;
static volatile uint8_t s_modem_usb_hub_port;

static const char *usb_speed_name(uint8_t speed)
{
    switch (speed) {
    case USB_SPEED_HIGH:
        return "HS";
    case USB_SPEED_FULL:
        return "FS";
    case USB_SPEED_LOW:
        return "LS";
    default:
        return "UNKNOWN";
    }
}

static const char *usb_event_name(uint8_t event)
{
    switch (event) {
    case 1:
        return "CONNECTED";
    case 2:
        return "DISCONNECTED";
    case 3:
        return "REMOVED";
    case 4:
        return "ENUM_DONE";
    default:
        return "OTHER";
    }
}

static void usbh_event_handler(uint8_t busid, uint8_t hub_index, uint8_t hub_port,
                               uint8_t intf, uint8_t event)
{
    struct usbh_hubport *hport = usbh_find_hubport(busid, hub_index, hub_port);
    uint8_t speed = hport ? hport->speed : USB_SPEED_UNKNOWN;

    if (busid == s_modem_usb_busid &&
        hub_index == s_modem_usb_hub_index &&
        hub_port == s_modem_usb_hub_port &&
        (event == 2U || event == 3U)) {
        s_modem_usb_speed = USB_SPEED_UNKNOWN;
    }

    LISA_LOGI(LOG_TAG, "USB bus=%u hub=%u port=%u intf=%u event=%u (%s), speed=%s",
              busid, hub_index, hub_port, intf, event, usb_event_name(event),
              usb_speed_name(speed));
}

static void usb_host_ensure_initialized(void)
{
    if (s_usb_host_initialized) {
        return;
    }

    LISA_LOGI(LOG_TAG, "Initializing USB host for modem AT backend");
    usbh_initialize(EC801E_USB_HOST_BUSID, EC801E_USB_HOST_BASE, usbh_event_handler);
    s_usb_host_initialized = true;
}

static bool matches_ec801e_at(const struct usbh_serial *serial)
{
    if (!serial || !serial->hport) {
        return false;
    }

    return serial->hport->device_desc.idVendor == EC801E_USB_VID &&
           serial->hport->device_desc.idProduct == EC801E_USB_PID_ECM &&
           serial->intf == EC801E_USB_AT_INTF_NUM;
}

static lisa_modem_t *try_open_usb_modem(void)
{
    char devname[16];

    for (int i = 0; i < EC801E_USB_AT_MAX_TTYS; ++i) {
        struct usbh_serial *serial;
        at_transport_t *transport;
        at_transport_usbh_serial_config_t cfg = AT_TRANSPORT_USBH_SERIAL_CONFIG_DEFAULT();
        lisa_modem_t *modem;

        (void)snprintf(devname, sizeof(devname), "/dev/ttyUSB%d", i);
        serial = usbh_serial_open(devname, USBH_SERIAL_O_RDWR | USBH_SERIAL_O_NONBLOCK);
        if (!serial) {
            continue;
        }

        if (!matches_ec801e_at(serial)) {
            usbh_serial_close(serial);
            continue;
        }

        cfg.rx_timeout_ms = EC801E_USB_AT_POLL_INTERVAL;
        transport = at_transport_usbh_serial_create(serial, true, &cfg);
        if (!transport) {
            usbh_serial_close(serial);
            continue;
        }

        s_modem_usb_speed = serial->hport->speed;
        s_modem_usb_busid = serial->hport->bus ? serial->hport->bus->busid : 0U;
        s_modem_usb_hub_index = serial->hport->parent ? serial->hport->parent->index : 0U;
        s_modem_usb_hub_port = serial->hport->port;

        LISA_LOGI(LOG_TAG,
                  "Found EC801E AT interface %u via %s (bus=%u hub=%u port=%u speed=%s)",
                  serial->intf, devname,
                  s_modem_usb_busid, s_modem_usb_hub_index, s_modem_usb_hub_port,
                  usb_speed_name(s_modem_usb_speed));
        modem = lisa_modem_create_with_transport(transport, true);
        if (modem) {
            return modem;
        }
    }

    return NULL;
}

bool lisa_modem_usb_at_init(void)
{
    bool announced = false;
    lisa_modem_t *modem;

    usb_host_ensure_initialized();

    while (1) {
        modem = try_open_usb_modem();
        if (modem) {
            LISA_LOGI(LOG_TAG, "EC801E USB AT modem ready");
#if defined(CONFIG_LISA_NET) && CONFIG_LISA_NET
            app_netdev_register("ec801e", 500);
#endif
            return true;
        }

        if (!announced) {
            LISA_LOGI(LOG_TAG, "Waiting for EC801E USB AT interface (intf=%u)",
                      EC801E_USB_AT_INTF_NUM);
            announced = true;
        }
        vTaskDelay(pdMS_TO_TICKS(EC801E_USB_AT_SCAN_DELAY_MS));
    }
}

const char *lisa_modem_usb_speed_name_get(void)
{
    return usb_speed_name(s_modem_usb_speed);
}

static int usb_host_hw_init(void)
{
    IP_CMN_SYS->REG_USB_CTRL1.bit.USBPHY_OUTCLKSEL = 0x1;
    IP_SYSCTRL->REG_PERI_CLK_CFG6.bit.ENA_USB_CLK = 0x1;
    IP_CMN_SYS->REG_USB_CTRL1.bit.USBC_CFG_IDDIG = 0x0;
    IP_CMN_SYS->REG_USB_CTRL1.bit.UTMI_DATABUS16_8 = 0x1;
    return 0;
}

SYS_INIT(usb_host_hw_init, SYS_INIT_LEVEL_PRE_DEVICES_INIT, 0);
