#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif


typedef struct{
    char id[40];
    char name[64];
}voice_msg_cloud_mcp_context_t;

typedef struct{
    voice_msg_cloud_mcp_context_t context;
    char command[64];
}voice_msg_cloud_recognized_command_t;

typedef struct{
    voice_msg_cloud_mcp_context_t context;
    char cmd[64];
    char time[32];
}voice_msg_cloud_recognition_cmd_timer_t;

typedef struct {
    char speaker_id[32];
    char speaker_name[32];
} voice_msg_cloud_speaker_profile_t;


#ifdef __cplusplus
}
#endif
