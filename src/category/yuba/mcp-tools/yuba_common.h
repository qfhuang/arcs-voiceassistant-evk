#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct{
    char cmd[64];
    char time[32];
}yuba_msg_recognition_cmd_timer_t;

/*
*
*/
int yuba_common_get_offline_tone_id_by_offline_command(char *offline_command, uint16_t *tone_id);

#ifdef __cplusplus
}
#endif
