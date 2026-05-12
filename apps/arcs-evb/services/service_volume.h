#ifndef SERVICE_VOLUME_H
#define SERVICE_VOLUME_H

#include <stdint.h>

#define SERVICE_VOLUME_MIN 0
#define SERVICE_VOLUME_MAX 50

void service_volume_init(void);
void service_volume_set(int volume);
int service_volume_get(void);
int service_volume_max_get(void);
void service_volume_adjust(int delta);

#endif
