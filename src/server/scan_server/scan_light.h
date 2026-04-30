#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

int scan_light_init(void);
int scan_light_set(bool on);

#ifdef __cplusplus
}
#endif
