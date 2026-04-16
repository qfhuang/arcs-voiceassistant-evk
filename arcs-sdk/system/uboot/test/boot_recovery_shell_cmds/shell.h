#ifndef SHELL_H
#define SHELL_H

#include <stdarg.h>

typedef struct Shell {
    int unused;
} Shell;

Shell *shellGetCurrent(void);
void shellPrint(Shell *sh, const char *fmt, ...);

#define SHELL_EXPORT_USER(...)
#define SHELL_EXPORT_CMD(...)
#define SHELL_CMD_PERMISSION(x) 0
#define SHELL_CMD_TYPE(x) 0
#define SHELL_TYPE_CMD_MAIN 0
#define SHELL_CMD_DISABLE_RETURN 0

#endif
