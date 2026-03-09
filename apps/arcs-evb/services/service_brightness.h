#ifndef SERVICE_BRIGHTNESS_H
#define SERVICE_BRIGHTNESS_H

#include <stdint.h>

void service_brightness_init(void);
void service_brightness_set(int brightness);
void service_brightness_set_no_save(int brightness);
void service_brightness_save(void);
int service_brightness_get(void);

#endif
