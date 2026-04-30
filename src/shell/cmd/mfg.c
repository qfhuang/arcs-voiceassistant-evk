#include "stdint.h"
#include "stdio.h"
#include "string.h"

#include "shell.h"
#include "ls_err.h"

extern ls_err_t wifi_mfg_exec(char *params, int32_t params_len);

static int mfg_cmd_handler(int argc, char **argv)
{
    char buf[256];
    int offset = 0;
    int remain;

    for (int i = 1; i < argc; i++) {
        remain = (int)sizeof(buf) - offset;
        if (remain <= 1) {
            break;
        }
        if (i > 1) {
            buf[offset++] = ' ';
            remain--;
        }
        int len = snprintf(buf + offset, remain, "%s", argv[i]);
        if (len >= remain) {
            offset = (int)sizeof(buf) - 1;
            break;
        }
        offset += len;
    }
    buf[offset] = '\0';

    if (offset == 0) {
        printf("Usage: mfg config|set|start|stop "
               "[-c <freq>] [-m <mcs idx>] [-s <b|g|n|ax>] "
               "[-l <payload length>] [-h]\n");
        return -1;
    }

    ls_err_t ret = wifi_mfg_exec(buf, offset + 1);
    if (ret != LS_OK) {
        printf("mfg exec failed: %d\n", ret);
    }

    return (int)ret;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 mfg, mfg_cmd_handler, wifi mfg rf test);
