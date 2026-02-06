#pragma once

#include <stdint.h>
#include "voice_msg_structure.h"

#ifdef __cplusplus
extern "C" {
#endif


/*
*
*/
int yuba_common_get_offline_tone_id_by_offline_command(char *offline_command, uint16_t *tone_id);

int yuba_common_mcp_response(const char *name, const char *id ,const char *content);
#ifdef __cplusplus
}
#endif
