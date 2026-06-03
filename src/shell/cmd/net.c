#include "cmd.h"
#include "pdk_msg.h"
#include "shell.h"

#include "lisa_modem_module.h"

#include <stdbool.h>
#include <string.h>

#define SHELL_NET_4G_UART_DEVICE "uart0"

static int shell_net_csq_to_dbm(int csq)
{
    if (csq < 0 || csq > 31) {
        return -150;
    }

    return -113 + (2 * csq);
}

static int shell_net_dbm_to_signal(int dbm)
{
    if (dbm == -150) {
        return 0;
    }

    if (dbm <= -106) {
        return 1;
    }
    if (dbm <= -86) {
        return 2;
    }

    return 3;
}

static int shell_net_parse_enable(const char *arg, int *enable)
{
    if (arg == NULL || enable == NULL) {
        return -1;
    }

    if (strcmp(arg, "1") == 0 || strcmp(arg, "on") == 0 || strcmp(arg, "enable") == 0) {
        *enable = 1;
        return 0;
    }

    if (strcmp(arg, "0") == 0 || strcmp(arg, "off") == 0 || strcmp(arg, "disable") == 0) {
        *enable = 0;
        return 0;
    }

    return -1;
}

static void shell_net_print_netstate(void)
{
    lisa_modem_status_t modem_status;
    int csq = 99;
    int ber = 99;
    int dbm;
    int signal;

    lisa_modem_status_clear(&modem_status);
    (void)lisa_modem_get_status(&modem_status);

    if (lisa_modem_get_default() != NULL) {
        (void)lisa_modem_get_signal_quality(&csq, &ber);
    }

    dbm = shell_net_csq_to_dbm(csq);
    signal = shell_net_dbm_to_signal(dbm);

    shellPrint(shellGetCurrent(), "+NETSTATE:state:%d,csq:%d,dbm:%d,ber:%d,signal:%d\n",
               (int)modem_status.last_error, csq, dbm, ber, signal);
}

static int neten_handler(int argc, char **argv)
{
    int enable;

    if (argc == 1) {
        shellPrint(shellGetCurrent(), "+NETEN:%d\n", lisa_modem_get_default() != NULL ? 1 : 0);
        return 0;
    }

    if (argc != 2 || shell_net_parse_enable(argv[1], &enable) != 0) {
        shellPrint(shellGetCurrent(), "Usage: neten <on|off|1|0>\n");
        return -1;
    }

    if (enable) {
        if (!lisa_modem_module_init(SHELL_NET_4G_UART_DEVICE)) {
            shellPrint(shellGetCurrent(), "ERROR\n");
            return -1;
        }

        shellPrint(shellGetCurrent(), "OK\n");
        return 0;
    }

    if (lisa_modem_get_default() != NULL && !lisa_modem_module_deinit()) {
        shellPrint(shellGetCurrent(), "ERROR\n");
        return -1;
    }

    shellPrint(shellGetCurrent(), "OK\n");
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN, neten,
                 neten_handler, enable or disable 4G module);

static int netstate_handler(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    shell_net_print_netstate();
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 netstate, netstate_handler, query 4G network state);

static int imei_handler(int argc, char **argv)
{
    char imei[32] = {0};

    (void)argc;
    (void)argv;

    (void)lisa_modem_get_imei(imei, sizeof(imei));
    shellPrint(shellGetCurrent(), "+IMEI:%s\n", imei);
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN, imei,
                 imei_handler, query 4G module IMEI);

static int iccid_handler(int argc, char **argv)
{
    char iccid[32] = {0};

    (void)argc;
    (void)argv;

    (void)lisa_modem_get_iccid(iccid, sizeof(iccid));
    shellPrint(shellGetCurrent(), "+ICCID:%s\n", iccid);
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN, iccid,
                 iccid_handler, query 4G SIM ICCID);
