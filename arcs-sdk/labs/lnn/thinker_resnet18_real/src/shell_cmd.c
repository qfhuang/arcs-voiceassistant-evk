/*
 * Copyright (c) 2026 Anhui Listenai Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include <shell.h>

#include "lnn_resnet18_real_cp.h"

static int cmd_lnn_run(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    Shell *shell = shellGetCurrent();
    int ret = lnn_request_recognition();

    if (ret == 0) {
        shellPrint(shell, "LNN recognition requested\n");
    } else if (ret == -1) {
        shellPrint(shell, "LNN AP is not ready\n");
    } else {
        shellPrint(shell, "LNN recognition is busy; use lnn_preview after completion\n");
    }

    return ret;
}

SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN),
    lnn_run,
    cmd_lnn_run,
    recognize the next camera frame
);

static int cmd_lnn_preview(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    lnn_resume_preview();
    shellPrint(shellGetCurrent(), "LNN preview resumed\n");
    return 0;
}

SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN),
    lnn_preview,
    cmd_lnn_preview,
    resume camera preview
);
