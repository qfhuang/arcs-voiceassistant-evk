#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "shell.h"
#include "cmd.h"
#include "at_client.h"
#include "lisa_modem_module.h"
#if defined(CONFIG_CHERRYUSB_HOST_CDC_ECM_NETIF) && CONFIG_CHERRYUSB_HOST_CDC_ECM_NETIF
#include "ec801e_usb_at.h"
#endif

#define MODEMCELL_AT_TIMEOUT_MS 3000U

static const char *modemcell_cereg_status_desc(int stat)
{
    switch (stat) {
        case 0:
            return "not registered";
        case 1:
            return "registered(home)";
        case 2:
            return "searching";
        case 3:
            return "registration denied";
        case 4:
            return "unknown";
        case 5:
            return "registered(roaming)";
        default:
            return "unknown status";
    }
}

static const char *modemcell_onoff_desc(int value)
{
    return value ? "on" : "off";
}

static const char *modemcell_csq_rssi_desc(int rssi)
{
    if (rssi == 99) {
        return "unknown";
    }
    if (rssi <= 9) {
        return "poor";
    }
    if (rssi <= 14) {
        return "fair";
    }
    if (rssi <= 19) {
        return "good";
    }
    if (rssi <= 30) {
        return "very good";
    }
    if (rssi == 31) {
        return "excellent";
    }
    return "invalid";
}

static const char *modemcell_csq_ber_desc(int ber)
{
    if (ber == 99) {
        return "unknown";
    }
    if (ber >= 0 && ber <= 7) {
        return "valid";
    }
    return "invalid";
}

static bool modemcell_print_known_line(const char *title, const char *line)
{
    int first;
    int second;
    int third;
    int fourth;
    char text1[32];
    char text2[32];
    char text3[32];
    char text4[32];

    if (strcmp(title, "AT") == 0) {
        return false;
    }

    if (strcmp(title, "CPIN") == 0 &&
        sscanf(line, "+CPIN: %31s", text1) == 1) {
        printf("CPIN: SIM %s (%s)\n",
               strcmp(text1, "READY") == 0 ? "ready" : text1,
               line);
        return true;
    }

    if (strcmp(title, "CEREG") == 0 &&
        sscanf(line, "+CEREG: %d,%d", &first, &second) == 2) {
        printf("CEREG: EPS %s, n=%d stat=%d (%s)\n",
               modemcell_cereg_status_desc(second),
               first,
               second,
               line);
        return true;
    }

    if (strcmp(title, "CGATT") == 0 &&
        sscanf(line, "+CGATT: %d", &first) == 1) {
        printf("CGATT: packet service %s (%s)\n",
               first ? "attached" : "detached",
               line);
        return true;
    }

    if (strcmp(title, "CSQ") == 0 &&
        sscanf(line, "+CSQ: %d,%d", &first, &second) == 2) {
        if (first >= 0 && first <= 31) {
            printf("CSQ: rssi=%d (%d dBm, %s), ber=%d (%s) (%s)\n",
                   first,
                   -113 + (2 * first),
                   modemcell_csq_rssi_desc(first),
                   second,
                   modemcell_csq_ber_desc(second),
                   line);
        } else {
            printf("CSQ: rssi=%d (%s), ber=%d (%s) (%s)\n",
                   first,
                   modemcell_csq_rssi_desc(first),
                   second,
                   modemcell_csq_ber_desc(second),
                   line);
        }
        return true;
    }

    if (strcmp(title, "QNETDEVCTL") == 0 &&
        sscanf(line, "+QNETDEVCTL: %d,%d,%d,%d", &first, &second, &third, &fourth) == 4) {
        printf("QNETDEVCTL: usb netcard %s, type=%d cid=%d urc=%s (%s)\n",
               fourth ? "connected" : "disconnected",
               first,
               second,
               modemcell_onoff_desc(third),
               line);
        return true;
    }

    if ((strcmp(title, "USBNet") == 0 || strcmp(title, "NAT") == 0) &&
        sscanf(line, "+QCFG: \"%31[^\"]\",%d", text1, &first) == 2) {
        printf("%s: %s=%d (%s) (%s)\n",
               title,
               text1,
               first,
               modemcell_onoff_desc(first),
               line);
        return true;
    }

    if (strcmp(title, "QNWINFO") == 0 &&
        sscanf(line, "+QNWINFO: \"%31[^\"]\",\"%31[^\"]\",\"%31[^\"]\",%d",
               text1, text2, text3, &first) == 4) {
        printf("QNWINFO: rat=%s operator=%s band=%s channel=%d (%s)\n",
               text1,
               text2,
               text3,
               first,
               line);
        return true;
    }

    if (strcmp(title, "SERVINGCELL") == 0 &&
        sscanf(line, "+QENG: \"%31[^\"]\",\"%31[^\"]\",\"%31[^\"]\",\"%31[^\"]\"",
               text1, text2, text3, text4) == 4) {
        printf("SERVINGCELL: state=%s rat=%s mode=%s (%s)\n",
               text2,
               text3,
               text4,
               line);
        return true;
    }

    return false;
}

static void modemcell_print_response(const char *title, const char *response)
{
    char text[512];
    char *line;
    bool printed = false;
    bool got_ok = false;
    bool known_printed = false;

    snprintf(text, sizeof(text), "%s", response ? response : "");

    line = strtok(text, "\r\n");
    while (line != NULL) {
        if (line[0] != '\0' &&
            strcmp(line, "OK") != 0 &&
            strcmp(line, "AT") != 0 &&
            strcmp(line, "ATE0") != 0) {
            if (modemcell_print_known_line(title, line)) {
                known_printed = true;
            }
            printed = true;
        }
        if (strcmp(line, "OK") == 0) {
            got_ok = true;
        }
        line = strtok(NULL, "\r\n");
    }

    if (known_printed) {
        return;
    }

    snprintf(text, sizeof(text), "%s", response ? response : "");
    printf("%s:", title);
    printed = false;
    line = strtok(text, "\r\n");
    while (line != NULL) {
        if (line[0] != '\0' &&
            strcmp(line, "OK") != 0 &&
            strcmp(line, "AT") != 0 &&
            strcmp(line, "ATE0") != 0) {
            printf("%s%s", printed ? " | " : " ", line);
        }
        line = strtok(NULL, "\r\n");
    }

    if (!printed && got_ok) {
        printf(" OK");
    }
    printf("\n");
}

static int modemcell_query_text(const char *title, const char *command)
{
    lisa_modem_t *modem;
    at_client_t *client;
    char response[512];

    if (title == NULL || command == NULL) {
        printf("modemcell invalid query\n");
        return -1;
    }

    modem = lisa_modem_get_default();
    if (modem == NULL) {
#if defined(CONFIG_CHERRYUSB_HOST_CDC_ECM_NETIF) && CONFIG_CHERRYUSB_HOST_CDC_ECM_NETIF
        if (ec801e_usb_at_query_text(command, response, sizeof(response), MODEMCELL_AT_TIMEOUT_MS) == 0) {
            modemcell_print_response(title, response);
            return 0;
        }
        printf("%s query failed via ECM USB AT: %s\n", title, command);
#else
        printf("modemcell default modem not ready\n");
#endif
        return -1;
    }

    client = lisa_modem_get_client(modem);
    if (client == NULL) {
        printf("modemcell at client not ready\n");
        return -1;
    }

    memset(response, 0, sizeof(response));
    if (!at_client_exec_text_cmd(client, command, response, sizeof(response), MODEMCELL_AT_TIMEOUT_MS)) {
        printf("%s query failed: %s\n", title, command);
        return -1;
    }

    modemcell_print_response(title, response);
    return 0;
}

static int modemcell_help(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    printf("modemcell            : show modem status, qnwinfo and servingcell\n");
    printf("modemcell all        : show modem status, qnwinfo and servingcell\n");
    printf("modemcell status     : show AT/ATI/CPIN/CEREG/CGATT/CSQ/QNETDEVCTL/usbnet/nat\n");
    printf("modemcell csq        : show signal quality via AT+CSQ\n");
    printf("modemcell band       : show current network info/band via AT+QNWINFO\n");
    printf("modemcell cell       : show serving cell detail via AT+QENG=\"servingcell\"\n");
    return 0;
}

static int modemcell_query_status(void)
{
    int ret = 0;

    if (modemcell_query_text("AT", "AT") != 0) {
        ret = -1;
    }
    if (modemcell_query_text("ATI", "ATI") != 0) {
        ret = -1;
    }
    if (modemcell_query_text("CPIN", "AT+CPIN?") != 0) {
        ret = -1;
    }
    if (modemcell_query_text("CEREG", "AT+CEREG?") != 0) {
        ret = -1;
    }
    if (modemcell_query_text("CGATT", "AT+CGATT?") != 0) {
        ret = -1;
    }
    if (modemcell_query_text("CSQ", "AT+CSQ") != 0) {
        ret = -1;
    }
    if (modemcell_query_text("QNETDEVCTL", "AT+QNETDEVCTL?") != 0) {
        ret = -1;
    }
    if (modemcell_query_text("USBNet", "AT+QCFG=\"usbnet\"") != 0) {
        ret = -1;
    }
    if (modemcell_query_text("NAT", "AT+QCFG=\"nat\"") != 0) {
        ret = -1;
    }

    return ret;
}

static int modemcell_cmd_handler(int argc, char **argv)
{
    int ret = 0;

    if (argc <= 1 || strcmp(argv[1], "all") == 0) {
        if (modemcell_query_status() != 0) {
            ret = -1;
        }
        if (modemcell_query_text("QNWINFO", "AT+QNWINFO") != 0) {
            ret = -1;
        }
        if (modemcell_query_text("SERVINGCELL", "AT+QENG=\"servingcell\"") != 0) {
            ret = -1;
        }
        return ret;
    }

    if (strcmp(argv[1], "status") == 0) {
        return modemcell_query_status();
    }

    if (strcmp(argv[1], "csq") == 0) {
        return modemcell_query_text("CSQ", "AT+CSQ");
    }

    if (strcmp(argv[1], "band") == 0) {
        return modemcell_query_text("QNWINFO", "AT+QNWINFO");
    }

    if (strcmp(argv[1], "cell") == 0) {
        return modemcell_query_text("SERVINGCELL", "AT+QENG=\"servingcell\"");
    }

    return modemcell_help(argc, argv);
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 modemcell, modemcell_cmd_handler, query modem band and serving cell);
