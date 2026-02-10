#ifndef SERVICE_VOLUME_H
#define SERVICE_VOLUME_H

#include <stdint.h>

void service_volume_init(void);
void service_volume_set(int volume);
void service_volume_set_no_save(int volume);
void service_volume_save(void);
int service_volume_get(void);
void service_volume_adjust(int delta);

#endif
