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
#include <string.h>

#include "ClockManager.h"
#include "arcs_ap.h"

#include "FreeRTOS.h"
#include "task.h"

#include "lwip/dhcp.h"
#include "lwip/dns.h"
#include "lwip/netif.h"
#include "lwip/tcpip.h"

#include "sys_init.h"
#include "usbh_core.h"
#include "usbh_serial.h"

#include "netdev_lwip.h"
#include "pdk_msg.h"

#define EC801E_USB_VID              0x2c7c
#define EC801E_USB_PID_ECM          0x0903
#define EC801E_USB_AT_INTF_NUM      3
#define EC801E_USB_AT_MAX_TTYS      4
#define EC801E_USB_AT_CMD_BUF_SIZE  64
#define EC801E_USB_AT_RESP_BUF_SIZE 512
#define EC801E_USB_AT_BOOT_DELAY_MS 3000
#define EC801E_USB_AT_SCAN_DELAY_MS 500
#define EC801E_USB_AT_POLL_INTERVAL 20
#define EC801E_USB_AT_CMD_TIMEOUT_MS 3000
#define EC801E_USB_AT_LINK_TIMEOUT_MS 15000
#define EC801E_USB_HOST_BUSID       0
#define EC801E_USB_HOST_BASE        0x41000000UL
#define EC801E_ECM_NETDEV_NAME      "ecm0"
#define EC801E_ECM_NETDEV_PRIORITY  200
#define EC801E_ECM_MONITOR_STACK_SIZE 2048
#define EC801E_ECM_MONITOR_PRIO       (tskIDLE_PRIORITY + 2)
#define EC801E_ECM_MONITOR_PERIOD_MS  500
#define EC801E_ECM_DOWN_GRACE_MS      30000
#define EC801E_ECM_IPV4_WAIT_TIMEOUT_MS 60000

struct ec801e_qnetdevctl_status {
    int type;
    int cid;
    int urc_enabled;
    int state;
};

struct ec801e_usb_at_port {
    struct usbh_serial *serial;
    char devname[16];
};

static bool s_usb_host_initialized;
static bool s_ecm_netdev_registered;
static bool s_ecm_monitor_started;
static bool s_lwip_initialized;
static volatile uint8_t s_modem_usb_speed;
static volatile uint8_t s_modem_usb_busid;
static volatile uint8_t s_modem_usb_hub_index;
static volatile uint8_t s_modem_usb_hub_port;

extern struct netif g_cdc_ecm_netif;

static void ec801e_ecm_clear_lwip_status(void);

static void ec801e_lwip_init_done(void *arg)
{
    TaskHandle_t waiting_task = (TaskHandle_t)arg;

    if (waiting_task != NULL) {
        xTaskNotifyGive(waiting_task);
    }
}

static bool ec801e_lwip_ensure_initialized(void)
{
    TaskHandle_t waiting_task;
    uint32_t notified;

    if (s_lwip_initialized) {
        return true;
    }

    waiting_task = xTaskGetCurrentTaskHandle();
    xTaskNotifyStateClear(waiting_task);

    LISA_LOGI(LOG_TAG, "Initializing lwIP core for ECM");
    tcpip_init(ec801e_lwip_init_done, waiting_task);

    notified = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5000));
    if (notified == 0U) {
        LISA_LOGE(LOG_TAG, "Timed out waiting for lwIP initialization");
        return false;
    }

    s_lwip_initialized = true;
    return true;
}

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
        ec801e_ecm_clear_lwip_status();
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

static void ec801e_usb_at_close(struct ec801e_usb_at_port *port)
{
    if (port->serial != NULL) {
        usbh_serial_close(port->serial);
        port->serial = NULL;
    }
    port->devname[0] = '\0';
}

static int ec801e_parse_qcfg_value(const char *text, const char *key, int *out_value)
{
    char pattern[32];
    const char *line;

    if (text == NULL || key == NULL || out_value == NULL) {
        return -1;
    }

    snprintf(pattern, sizeof(pattern), "+QCFG: \"%s\",", key);
    line = strstr(text, pattern);
    if (line == NULL) {
        return -1;
    }

    line += strlen(pattern);
    if (sscanf(line, "%d", out_value) != 1) {
        return -1;
    }

    return 0;
}

static int ec801e_parse_qnetdevctl(const char *text, struct ec801e_qnetdevctl_status *out_status)
{
    const char *line;

    if (text == NULL || out_status == NULL) {
        return -1;
    }

    line = strstr(text, "+QNETDEVCTL:");
    if (line == NULL) {
        return -1;
    }

    if (sscanf(line, "+QNETDEVCTL: %d,%d,%d,%d",
               &out_status->type,
               &out_status->cid,
               &out_status->urc_enabled,
               &out_status->state) != 4) {
        return -1;
    }

    return 0;
}

static int ec801e_usb_at_configure(struct usbh_serial *serial)
{
    struct usbh_serial_termios termios;

    memset(&termios, 0, sizeof(termios));
    termios.baudrate = 115200;
    termios.stopbits = USBH_SERIAL_STOPBITS_1;
    termios.parity = USBH_SERIAL_PARITY_NONE;
    termios.databits = USBH_SERIAL_DATABITS_8;
    termios.rtscts = false;
    termios.rx_timeout = EC801E_USB_AT_POLL_INTERVAL;
    return usbh_serial_control(serial, USBH_SERIAL_CMD_SET_ATTR, &termios);
}

static int ec801e_usb_at_try_open(struct ec801e_usb_at_port *port)
{
    char devname[16];

    for (int i = 0; i < EC801E_USB_AT_MAX_TTYS; ++i) {
        struct usbh_serial *serial;

        (void)snprintf(devname, sizeof(devname), "/dev/ttyUSB%d", i);
        serial = usbh_serial_open(devname, USBH_SERIAL_O_RDWR | USBH_SERIAL_O_NONBLOCK);
        if (!serial) {
            continue;
        }

        if (!matches_ec801e_at(serial)) {
            usbh_serial_close(serial);
            continue;
        }

        if (ec801e_usb_at_configure(serial) < 0) {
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

        port->serial = serial;
        strncpy(port->devname, devname, sizeof(port->devname) - 1);
        port->devname[sizeof(port->devname) - 1] = '\0';
        return 0;
    }

    return -1;
}

static int ec801e_usb_at_open_wait(struct ec801e_usb_at_port *port)
{
    bool announced = false;

    while (1) {
        if (ec801e_usb_at_try_open(port) == 0) {
            return 0;
        }

        if (!announced) {
            LISA_LOGI(LOG_TAG, "Waiting for EC801E USB AT interface (intf=%u)",
                      EC801E_USB_AT_INTF_NUM);
            announced = true;
        }
        vTaskDelay(pdMS_TO_TICKS(EC801E_USB_AT_SCAN_DELAY_MS));
    }
}

static void ec801e_usb_at_drain(struct usbh_serial *serial)
{
    char scratch[64];

    while (usbh_serial_read(serial, scratch, sizeof(scratch)) > 0) {
    }
}

static bool ec801e_usb_at_response_has_ok(const char *response)
{
    return strstr(response, "\r\nOK\r\n") != NULL ||
           strstr(response, "\nOK\r\n") != NULL ||
           strcmp(response, "OK\r\n") == 0;
}

static bool ec801e_usb_at_response_has_error(const char *response)
{
    return strstr(response, "ERROR") != NULL;
}

static int ec801e_usb_at_command(struct usbh_serial *serial, const char *command,
                                 char *response, size_t response_size, uint32_t timeout_ms)
{
    TickType_t start;
    char txbuf[EC801E_USB_AT_CMD_BUF_SIZE];
    char rxbuf[64];
    size_t used = 0;
    int len;

    if (serial == NULL || command == NULL || response == NULL || response_size == 0) {
        return -1;
    }

    ec801e_usb_at_drain(serial);

    len = snprintf(txbuf, sizeof(txbuf), "%s\r\n", command);
    if (len <= 0 || (size_t)len >= sizeof(txbuf)) {
        return -1;
    }

    len = usbh_serial_write(serial, txbuf, (uint32_t)len);
    if (len <= 0 || (size_t)len != strlen(txbuf)) {
        return -1;
    }

    response[0] = '\0';
    start = xTaskGetTickCount();
    while ((uint32_t)((xTaskGetTickCount() - start) * portTICK_PERIOD_MS) < timeout_ms) {
        int ret;

        ret = usbh_serial_read(serial, rxbuf, sizeof(rxbuf) - 1);
        if (ret > 0) {
            size_t copy_len = (size_t)ret;

            rxbuf[ret] = '\0';
            if ((used + copy_len) >= (response_size - 1)) {
                copy_len = (response_size - 1) - used;
            }
            memcpy(&response[used], rxbuf, copy_len);
            used += copy_len;
            response[used] = '\0';

            if (ec801e_usb_at_response_has_ok(response)) {
                return 0;
            }
            if (ec801e_usb_at_response_has_error(response)) {
                return -1;
            }
        } else if (ret < 0) {
            return -1;
        }

        vTaskDelay(pdMS_TO_TICKS(EC801E_USB_AT_POLL_INTERVAL));
    }

    return -1;
}

static int ec801e_usb_at_expect_ok(struct usbh_serial *serial, const char *command)
{
    char response[EC801E_USB_AT_RESP_BUF_SIZE];
    int ret;

    LISA_LOGI(LOG_TAG, "AT >> %s", command);
    ret = ec801e_usb_at_command(serial, command, response, sizeof(response),
                                EC801E_USB_AT_CMD_TIMEOUT_MS);
    if (ret < 0) {
        LISA_LOGE(LOG_TAG, "AT command failed: %s, response=%s", command, response);
    }
    return ret;
}

static int ec801e_usb_at_query_qcfg(struct usbh_serial *serial, const char *key, int *value)
{
    char command[32];
    char response[EC801E_USB_AT_RESP_BUF_SIZE];
    int ret;

    snprintf(command, sizeof(command), "AT+QCFG=\"%s\"", key);
    ret = ec801e_usb_at_command(serial, command, response, sizeof(response),
                                EC801E_USB_AT_CMD_TIMEOUT_MS);
    if (ret < 0) {
        LISA_LOGE(LOG_TAG, "AT query failed: %s, response=%s", command, response);
        return ret;
    }

    ret = ec801e_parse_qcfg_value(response, key, value);
    if (ret < 0) {
        LISA_LOGE(LOG_TAG, "AT parse failed for %s, response=%s", key, response);
        return ret;
    }

    LISA_LOGI(LOG_TAG, "%s=%d", key, *value);
    return 0;
}

static int ec801e_usb_at_query_qnetdevctl(struct usbh_serial *serial,
                                          struct ec801e_qnetdevctl_status *status)
{
    char response[EC801E_USB_AT_RESP_BUF_SIZE];
    int ret;

    ret = ec801e_usb_at_command(serial, "AT+QNETDEVCTL?", response, sizeof(response),
                                EC801E_USB_AT_CMD_TIMEOUT_MS);
    if (ret < 0) {
        LISA_LOGE(LOG_TAG, "AT query failed: AT+QNETDEVCTL?, response=%s", response);
        return ret;
    }

    ret = ec801e_parse_qnetdevctl(response, status);
    if (ret < 0) {
        LISA_LOGE(LOG_TAG, "AT parse failed for QNETDEVCTL, response=%s", response);
        return ret;
    }

    LISA_LOGI(LOG_TAG, "QNETDEVCTL type=%d cid=%d urc=%d state=%d",
              status->type, status->cid, status->urc_enabled, status->state);
    return 0;
}

static int ec801e_usb_at_session_ready(struct usbh_serial *serial)
{
    if (ec801e_usb_at_expect_ok(serial, "AT") < 0) {
        return -1;
    }
    if (ec801e_usb_at_expect_ok(serial, "ATE0") < 0) {
        return -1;
    }
    return 0;
}

static int ec801e_usb_at_fix_usb_mode(struct usbh_serial *serial, bool *needs_reboot)
{
    int usbnet = -1;
    int nat = -1;

    *needs_reboot = false;

    if (ec801e_usb_at_query_qcfg(serial, "usbnet", &usbnet) < 0) {
        return -1;
    }
    if (ec801e_usb_at_query_qcfg(serial, "nat", &nat) < 0) {
        return -1;
    }

    if (usbnet != 1) {
        if (ec801e_usb_at_expect_ok(serial, "AT+QCFG=\"usbnet\",1") < 0) {
            return -1;
        }
        *needs_reboot = true;
    }

    if (nat != 1) {
        if (ec801e_usb_at_expect_ok(serial, "AT+QCFG=\"nat\",1") < 0) {
            return -1;
        }
        *needs_reboot = true;
    }

    return 0;
}

static int ec801e_usb_at_connect_netcard(struct usbh_serial *serial)
{
    TickType_t start;
    struct ec801e_qnetdevctl_status status = { 0 };

    if (ec801e_usb_at_query_qnetdevctl(serial, &status) == 0 &&
        status.type == 3 && status.cid == 1 && status.urc_enabled == 1 && status.state == 1) {
        return 0;
    }

    if (ec801e_usb_at_expect_ok(serial, "AT+QNETDEVCTL=3,1,1") < 0) {
        return -1;
    }

    start = xTaskGetTickCount();
    while ((uint32_t)((xTaskGetTickCount() - start) * portTICK_PERIOD_MS) <
           EC801E_USB_AT_LINK_TIMEOUT_MS) {
        if (ec801e_usb_at_query_qnetdevctl(serial, &status) == 0 &&
            status.type == 3 && status.cid == 1 && status.urc_enabled == 1 && status.state == 1) {
            return 0;
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }

    return -1;
}

static int ec801e_usb_prepare_for_ecm(void)
{
    struct ec801e_usb_at_port port = { 0 };
    bool rebooted = false;

    while (1) {
        bool needs_reboot = false;

        ec801e_usb_at_open_wait(&port);

        if (ec801e_usb_at_session_ready(port.serial) < 0) {
            ec801e_usb_at_close(&port);
            vTaskDelay(pdMS_TO_TICKS(EC801E_USB_AT_SCAN_DELAY_MS));
            continue;
        }

        if (ec801e_usb_at_fix_usb_mode(port.serial, &needs_reboot) < 0) {
            ec801e_usb_at_close(&port);
            return -1;
        }

        if (needs_reboot) {
            if (rebooted) {
                LISA_LOGE(LOG_TAG, "USB mode still requires reboot after recovery cycle");
                ec801e_usb_at_close(&port);
                return -1;
            }

            if (ec801e_usb_at_expect_ok(port.serial, "AT+CFUN=1,1") < 0) {
                ec801e_usb_at_close(&port);
                return -1;
            }

            LISA_LOGI(LOG_TAG, "USB mode updated, waiting for module reboot");
            rebooted = true;
            ec801e_usb_at_close(&port);
            vTaskDelay(pdMS_TO_TICKS(EC801E_USB_AT_BOOT_DELAY_MS));
            continue;
        }

        if (ec801e_usb_at_connect_netcard(port.serial) < 0) {
            LISA_LOGE(LOG_TAG, "Failed to bring up USB netcard with QNETDEVCTL");
            ec801e_usb_at_close(&port);
            return -1;
        }

        ec801e_usb_at_close(&port);
        LISA_LOGI(LOG_TAG, "EC801E USB ECM preparation complete");
        return 0;
    }
}

static bool ec801e_ecm_netif_has_ipv4(const struct netif *netif)
{
    if (netif == NULL) {
        return false;
    }

    return !ip_addr_isany_val(netif->ip_addr);
}

static bool ec801e_ecm_netif_ready(void)
{
    struct netif *netif = &g_cdc_ecm_netif;

    return netif_is_up(netif) &&
           netif_is_link_up(netif) &&
           ec801e_ecm_netif_has_ipv4(netif);
}

static void ec801e_ecm_sync_lwip_status(void)
{
    struct netif *netif = &g_cdc_ecm_netif;
    uint32_t dns0 = dns_getserver(0)->addr;
    uint32_t dns1 = dns_getserver(1)->addr;

    netdev_lwip_update_status(true, true);
    netdev_lwip_update_ip_info(netif->ip_addr.addr,
                               netif->netmask.addr,
                               netif->gw.addr);
    netdev_lwip_update_dns(0, dns0);
    netdev_lwip_update_dns(1, dns1);
}

static void ec801e_ecm_clear_lwip_status(void)
{
    netdev_lwip_update_status(false, false);
    netdev_lwip_update_ip_info(0, 0, 0);
    netdev_lwip_update_dns(0, 0);
    netdev_lwip_update_dns(1, 0);
}

static void ec801e_ecm_monitor_task(void *arg)
{
    struct netif *netif = &g_cdc_ecm_netif;
    bool last_ready = ec801e_ecm_netif_ready();
    TickType_t last_good_tick = last_ready ? xTaskGetTickCount() : 0;

    (void)arg;

    if (last_ready) {
        ec801e_ecm_sync_lwip_status();
    } else {
        ec801e_ecm_clear_lwip_status();
    }

    while (1) {
        TickType_t now = xTaskGetTickCount();
        bool raw_ready = ec801e_ecm_netif_ready();
        bool ready = raw_ready;

        if (raw_ready) {
            last_good_tick = now;
        } else if (last_ready && last_good_tick != 0 &&
                   (now - last_good_tick) < pdMS_TO_TICKS(EC801E_ECM_DOWN_GRACE_MS)) {
            ready = true;
        }

        if (ready) {
            ec801e_ecm_sync_lwip_status();
        } else {
            LISA_LOGW(LOG_TAG,
                      "ECM not ready: up=%d link=%d has_ip=%d dhcp=%d ip=%s",
                      netif_is_up(netif),
                      netif_is_link_up(netif),
                      ec801e_ecm_netif_has_ipv4(netif),
                      dhcp_supplied_address(netif),
                      ipaddr_ntoa(&netif->ip_addr));
            ec801e_ecm_clear_lwip_status();
        }

        if (ready != last_ready) {
            if (ready) {
                LISA_LOGI(LOG_TAG, "ECM netif reconnected, publishing IP ready");
                pdk_msg_pub(PDK_MSG_SYSTEM_NETWORK_IP_READY, NULL, 0);
            } else {
                LISA_LOGW(LOG_TAG, "ECM netif lost, publishing network disconnected");
                pdk_msg_pub(PDK_MSG_SYSTEM_NETWORK_DISCONNECTED, NULL, 0);
            }
            last_ready = ready;
        }

        vTaskDelay(pdMS_TO_TICKS(EC801E_ECM_MONITOR_PERIOD_MS));
    }
}

static void ec801e_ecm_monitor_start(void)
{
    BaseType_t ret;

    if (s_ecm_monitor_started) {
        return;
    }

    ret = xTaskCreate(ec801e_ecm_monitor_task, "ecm_mon",
                      EC801E_ECM_MONITOR_STACK_SIZE, NULL,
                      EC801E_ECM_MONITOR_PRIO, NULL);
    if (ret != pdPASS) {
        LISA_LOGE(LOG_TAG, "Failed to start ECM monitor task");
        return;
    }

    s_ecm_monitor_started = true;
}

static bool ec801e_wait_for_ecm_ipv4(void)
{
    bool announced = false;
    TickType_t start = xTaskGetTickCount();

    while (1) {
        if (ec801e_ecm_netif_ready()) {
            struct netif *netif = &g_cdc_ecm_netif;
            char ip_buf[IPADDR_STRLEN_MAX];
            char gw_buf[IPADDR_STRLEN_MAX];

            ec801e_ecm_sync_lwip_status();
            ipaddr_ntoa_r(&netif->ip_addr, ip_buf, sizeof(ip_buf));
            ipaddr_ntoa_r(&netif->gw, gw_buf, sizeof(gw_buf));
            LISA_LOGI(LOG_TAG, "ECM IPv4 ready: ip=%s gw=%s",
                      ip_buf, gw_buf);
            return true;
        }

        if (!announced) {
            LISA_LOGI(LOG_TAG, "Waiting for ECM netif and DHCP lease");
            announced = true;
        }

        if ((uint32_t)((xTaskGetTickCount() - start) * portTICK_PERIOD_MS) >=
            EC801E_ECM_IPV4_WAIT_TIMEOUT_MS) {
            LISA_LOGE(LOG_TAG, "Timed out waiting for ECM IPv4 after %u ms",
                      EC801E_ECM_IPV4_WAIT_TIMEOUT_MS);
            return false;
        }

        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

bool lisa_modem_usb_at_init(void)
{
    if (!ec801e_lwip_ensure_initialized()) {
        return false;
    }

    usb_host_ensure_initialized();

    if (!s_ecm_netdev_registered) {
        if (netdev_lwip_register(EC801E_ECM_NETDEV_NAME, EC801E_ECM_NETDEV_PRIORITY) == 0) {
            s_ecm_netdev_registered = true;
            ec801e_ecm_clear_lwip_status();
        } else {
            LISA_LOGE(LOG_TAG, "Failed to register ECM lwIP netdev");
            return false;
        }
    }

    if (ec801e_usb_prepare_for_ecm() < 0) {
        return false;
    }

    bool ready = ec801e_wait_for_ecm_ipv4();
    ec801e_ecm_monitor_start();
    return ready;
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
