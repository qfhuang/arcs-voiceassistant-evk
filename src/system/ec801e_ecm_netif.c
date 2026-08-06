/*
 * Copyright (c) 2026, LISTENAI
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * EC801E USB CDC ECM network-card initialization.
 */

#define LOG_TAG "ec801e_ecm"
#include <lisa_log.h>

#include <stdbool.h>
#include <stdint.h>

#include "ClockManager.h"
#include "arcs_ap.h"

#include "FreeRTOS.h"
#include "task.h"

#include "lwip/dhcp.h"
#include "lwip/dns.h"
#include "lwip/ip_addr.h"
#include "lwip/netif.h"
#include "lwip/tcpip.h"

#include "pdk_msg.h"
#include "sys_init.h"
#include "usbh_core.h"

#include "ec801e_ecm_netif.h"
#include "ec801e_usb_at.h"
#include "startup_trace.h"
#if defined(CONFIG_LISA_NET) && CONFIG_LISA_NET
#include "netdev_lwip.h"
#endif

#define EC801E_USB_HOST_BUSID       0
#define EC801E_USB_HOST_BASE        0x41000000UL

#define EC801E_ECM_NETDEV_NAME      "ecm0"
#define EC801E_ECM_NETDEV_PRIORITY  200
#define EC801E_ECM_NETDEV_DNS_COUNT 2
#define EC801E_ECM_READY_POLL_MS    1000
#define EC801E_ECM_RETRY_DELAY_MS   5000
#define EC801E_ECM_TASK_STACK_SIZE  4096

static bool s_usb_host_initialized;
static bool s_lwip_initialized;
static bool s_ecm_task_started;

static void lwip_ensure_initialized(void)
{
    if (s_lwip_initialized) {
        return;
    }

    LISA_LOGI(LOG_TAG, "Initializing lwIP core for EC801E ECM");
    tcpip_init(NULL, NULL);
    s_lwip_initialized = true;
}

static void usbh_event_handler(uint8_t busid, uint8_t hub_index, uint8_t hub_port,
                               uint8_t intf, uint8_t event)
{
    LISA_LOGI(LOG_TAG, "USB bus=%u hub=%u port=%u intf=%u event=%u",
              busid, hub_index, hub_port, intf, event);

    if (event == USBH_EVENT_DEVICE_CONFIGURED) {
        startup_trace_mark("ecm.usb.device_configured");
    } else if (event == USBH_EVENT_INTERFACE_START) {
        startup_trace_mark("ecm.usb.interface_started");
    }
}

static void usb_host_ensure_initialized(void)
{
    if (s_usb_host_initialized) {
        return;
    }

    startup_trace_mark("ecm.usb_host.init.begin");
    lwip_ensure_initialized();
    LISA_LOGI(LOG_TAG, "Initializing USB host for EC801E ECM/AT backend");
    usbh_initialize(EC801E_USB_HOST_BUSID, EC801E_USB_HOST_BASE, usbh_event_handler);
    s_usb_host_initialized = true;
    startup_trace_mark("ecm.usb_host.init.done");
}

#if defined(CONFIG_LISA_NET) && CONFIG_LISA_NET
static int ec801e_ecm_register_netdev(void)
{
    static bool registered;

    if (registered) {
        return 0;
    }

    if (netdev_lwip_register(EC801E_ECM_NETDEV_NAME, EC801E_ECM_NETDEV_PRIORITY) != 0) {
        LISA_LOGE(LOG_TAG, "Failed to register %s lwIP netdev", EC801E_ECM_NETDEV_NAME);
        return -1;
    }

    registered = true;
    return 0;
}

static void ec801e_ecm_update_netdev(struct netif *netif)
{
    netdev_lwip_update_ip_info(ip4_addr_get_u32(netif_ip4_addr(netif)),
                               ip4_addr_get_u32(netif_ip4_netmask(netif)),
                               ip4_addr_get_u32(netif_ip4_gw(netif)));

    for (uint8_t i = 0; i < DNS_MAX_SERVERS && i < EC801E_ECM_NETDEV_DNS_COUNT; ++i) {
        const ip_addr_t *dns_server = dns_getserver(i);

        if (dns_server != NULL && !ip_addr_isany(dns_server) && IP_IS_V4(dns_server)) {
            netdev_lwip_update_dns(i, ip_addr_get_ip4_u32(dns_server));
        }
    }

    netdev_lwip_update_status(true, true);
}

static void ec801e_ecm_mark_netdev_down(void)
{
    netdev_lwip_update_status(false, false);
}
#else
static int ec801e_ecm_register_netdev(void)
{
    return 0;
}

static void ec801e_ecm_update_netdev(struct netif *netif)
{
    (void)netif;
}

static void ec801e_ecm_mark_netdev_down(void)
{
}
#endif

static bool ec801e_ecm_netif_ready(struct netif **ready_netif)
{
    struct netif *netif = netif_default;

    if (ready_netif != NULL) {
        *ready_netif = netif;
    }

    return netif != NULL && netif_is_up(netif) && dhcp_supplied_address(netif);
}

static void ec801e_ecm_log_netif_info(const struct netif *netif)
{
    LISA_LOGI(LOG_TAG, "ECM IPv4=%s", ipaddr_ntoa(netif_ip_addr4(netif)));
    LISA_LOGI(LOG_TAG, "ECM netmask=%s", ipaddr_ntoa(netif_ip_netmask4(netif)));
    LISA_LOGI(LOG_TAG, "ECM gateway=%s", ipaddr_ntoa(netif_ip_gw4(netif)));

    for (uint8_t i = 0; i < DNS_MAX_SERVERS; ++i) {
        const ip_addr_t *dns_server = dns_getserver(i);

        if (dns_server != NULL && !ip_addr_isany(dns_server)) {
            LISA_LOGI(LOG_TAG, "ECM DNS[%u]=%s", i, ipaddr_ntoa(dns_server));
        }
    }
}

static void ec801e_ecm_task(void *arg)
{
    bool prepared = false;
    bool ip_ready_published = false;
    bool waiting_logged = false;

    (void)arg;
    startup_trace_mark("ecm.task.begin");

    while (1) {
        struct netif *netif = NULL;

        if (!prepared) {
            if (ec801e_usb_prepare_for_ecm() < 0) {
                LISA_LOGE(LOG_TAG, "EC801E ECM preparation failed, retrying in %u ms",
                          EC801E_ECM_RETRY_DELAY_MS);
                vTaskDelay(pdMS_TO_TICKS(EC801E_ECM_RETRY_DELAY_MS));
                continue;
            }
            prepared = true;
            waiting_logged = false;
            startup_trace_mark("ecm.at.prepare.done");
        }

        if (!ec801e_ecm_netif_ready(&netif)) {
            if (!waiting_logged) {
                LISA_LOGI(LOG_TAG, "Waiting for ECM netif and DHCP lease");
                waiting_logged = true;
            }
            if (ip_ready_published) {
                LISA_LOGW(LOG_TAG, "ECM netif lost, waiting for reconnect");
                ec801e_ecm_mark_netdev_down();
                pdk_msg_pub(PDK_MSG_SYSTEM_NETWORK_PROBE_FAIL, NULL, 0);
                ip_ready_published = false;
                prepared = false;
            }
            vTaskDelay(pdMS_TO_TICKS(EC801E_ECM_READY_POLL_MS));
            continue;
        }

        if (!ip_ready_published) {
            LISA_LOGI(LOG_TAG, "ECM netif DHCP lease is ready");
            ec801e_ecm_log_netif_info(netif);
            ec801e_ecm_update_netdev(netif);
            pdk_msg_pub(PDK_MSG_SYSTEM_NETWORK_IP_READY, NULL, 0);
            startup_trace_mark("ecm.dhcp.ip_ready");
            ip_ready_published = true;
            waiting_logged = false;
        }

        vTaskDelay(pdMS_TO_TICKS(EC801E_ECM_RETRY_DELAY_MS));
    }
}

bool ec801e_ecm_netif_init(void)
{
    usb_host_ensure_initialized();

    if (ec801e_ecm_register_netdev() != 0) {
        return false;
    }

    if (s_ecm_task_started) {
        return true;
    }

    if (xTaskCreate(ec801e_ecm_task, "ec801e_ecm", EC801E_ECM_TASK_STACK_SIZE, NULL,
                    CONFIG_USBHOST_PSC_PRIO + 1, NULL) != pdPASS) {
        LISA_LOGE(LOG_TAG, "Failed to create EC801E ECM task");
        return false;
    }

    s_ecm_task_started = true;
    return true;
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
