#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "shell.h"
#include "cmd.h"
#include "at_client.h"
#include "lisa_modem_module.h"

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
        printf("modemcell default modem not ready\n");
        return -1;
    }

    client = lisa_modem_get_client(modem);
    if (client == NULL) {
        printf("modemcell at client not ready\n");
        return -1;
    }

    memset(response, 0, sizeof(response));
    if (!at_client_exec_text_cmd(client, command, response, sizeof(response), 1500U)) {
        printf("%s query failed: %s\n", title, command);
        return -1;
    }

    printf("%s: %s\n", title, response);
    return 0;
}

static int modemcell_help(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    printf("modemcell            : show qnwinfo and servingcell\n");
    printf("modemcell all        : show qnwinfo and servingcell\n");
    printf("modemcell band       : show current network info/band via AT+QNWINFO\n");
    printf("modemcell cell       : show serving cell detail via AT+QENG=\"servingcell\"\n");
    return 0;
}

static int modemcell_cmd_handler(int argc, char **argv)
{
    int ret = 0;

    if (argc <= 1 || strcmp(argv[1], "all") == 0) {
        if (modemcell_query_text("QNWINFO", "AT+QNWINFO") != 0) {
            ret = -1;
        }
        if (modemcell_query_text("SERVINGCELL", "AT+QENG=\"servingcell\"") != 0) {
            ret = -1;
        }
        return ret;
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
