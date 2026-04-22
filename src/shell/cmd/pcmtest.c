#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "shell.h"
#include "cmd.h"
#include "player_mgr.h"
#include "pcm_channel_bridge.h"
#include "pcm_channel_service.h"
#include "pcm_flash_channel.h"
#include "app_tone.h"
#include "tone.h"

typedef struct {
    bool active;
    int last_event;
    int last_reason;
    pcm_flash_channel_config_t last_config;
} pcmtest_session_t;

static int pcmtest_cmd_help(int argc, char **argv);

static pcmtest_session_t s_pcmtest_session = {
    .active = false,
    .last_event = -1,
    .last_reason = 0,
};

static const char *_pcmtest_event_name(int event)
{
    switch (event) {
    case PCM_CHANNEL_BRIDGE_EVENT_PREEMPTED:
        return "PREEMPTED";
    case PCM_CHANNEL_BRIDGE_EVENT_RESUMED:
        return "RESUMED";
    case PCM_CHANNEL_BRIDGE_EVENT_STOPPED:
        return "STOPPED";
    case PCM_CHANNEL_BRIDGE_EVENT_ERROR:
        return "ERROR";
    default:
        return "NONE";
    }
}

static const char *_pcmtest_player_name(int player_id)
{
    switch (player_id) {
    case AIP:
        return "AIP";
    case TTS:
        return "TTS";
    case ALERT:
        return "ALERT";
    case CONTENT:
        return "CONTENT";
    case LOCAL:
        return "LOCAL";
    case PCM_STREAM:
        return "PCM_STREAM";
    default:
        return "UNKNOWN";
    }
}

static int _pcmtest_parse_u32(const char *text, uint32_t *value)
{
    char *end = NULL;
    unsigned long parsed;

    if (text == NULL || value == NULL || text[0] == '\0') {
        return -1;
    }

    parsed = strtoul(text, &end, 0);
    if (end == text || (end != NULL && end[0] != '\0')) {
        return -1;
    }

    *value = (uint32_t)parsed;
    return 0;
}

static void _pcmtest_dump_config(const pcm_flash_channel_config_t *config)
{
    if (config == NULL) {
        return;
    }

    printf("  addr=0x%08x size=%u rate=%u frame=%u ch=%u bits=%u loop=%u\n",
           (unsigned int)config->flash_addr,
           (unsigned int)config->data_size,
           (unsigned int)config->sample_rate,
           (unsigned int)config->frame_bytes,
           (unsigned int)config->channels,
           (unsigned int)config->bits_per_sample,
           config->loop ? 1U : 0U);
}

static void _pcmtest_bridge_event_cb(pcm_channel_bridge_event_e event, int reason, void *arg)
{
    (void)arg;

    s_pcmtest_session.last_event = (int)event;
    s_pcmtest_session.last_reason = reason;

    if (event == PCM_CHANNEL_BRIDGE_EVENT_STOPPED ||
        event == PCM_CHANNEL_BRIDGE_EVENT_ERROR) {
        s_pcmtest_session.active = false;
    }

    if (event == PCM_CHANNEL_BRIDGE_EVENT_ERROR) {
        printf("pcmtest event=%s reason=%d\n", _pcmtest_event_name(event), reason);
        return;
    }

    printf("pcmtest event=%s by=%s(%d)\n",
           _pcmtest_event_name(event),
           _pcmtest_player_name(reason),
           reason);
}

static int _pcmtest_start(int argc, char **argv)
{
    pcm_flash_channel_config_t config;
    uint32_t loop_value = 0;
    int ret;

    if (argc > 5) {
        return pcmtest_cmd_help(argc, argv);
    }

    pcm_flash_channel_fill_default_config(&config);

    if (argc >= 1 && _pcmtest_parse_u32(argv[0], &config.flash_addr) != 0) {
        printf("invalid flash address: %s\n", argv[0]);
        return -1;
    }

    if (argc >= 2 && _pcmtest_parse_u32(argv[1], &config.data_size) != 0) {
        printf("invalid data size: %s\n", argv[1]);
        return -1;
    }

    if (argc >= 3 && _pcmtest_parse_u32(argv[2], &config.sample_rate) != 0) {
        printf("invalid sample rate: %s\n", argv[2]);
        return -1;
    }

    if (argc >= 4 && _pcmtest_parse_u32(argv[3], &config.frame_bytes) != 0) {
        printf("invalid frame bytes: %s\n", argv[3]);
        return -1;
    }

    if (argc >= 5) {
        if (_pcmtest_parse_u32(argv[4], &loop_value) != 0 || loop_value > 1U) {
            printf("invalid loop flag: %s\n", argv[4]);
            return -1;
        }
        config.loop = (loop_value != 0U);
    }

    if (s_pcmtest_session.active) {
        printf("pcmtest is already active\n");
        return -1;
    }

    /*
     * A previous validation run may have ended naturally and left the generic
     * service in a stopped-but-not-reset state. Clear it before starting again.
     */
    (void)pcm_channel_service_stop();

    printf("starting flash pcm source:\n");
    _pcmtest_dump_config(&config);

    ret = pcm_channel_service_start_flash(&config, _pcmtest_bridge_event_cb, NULL);
    if (ret != 0) {
        printf("pcmtest start failed: %d\n", ret);
        return ret;
    }

    s_pcmtest_session.active = true;
    s_pcmtest_session.last_event = -1;
    s_pcmtest_session.last_reason = 0;
    s_pcmtest_session.last_config = config;
    printf("pcmtest started\n");
    return 0;
}

static int _pcmtest_stop(int argc, char **argv)
{
    int ret;

    (void)argc;
    (void)argv;

    ret = pcm_channel_service_stop();
    if (ret != 0) {
        printf("pcmtest stop failed: %d\n", ret);
        return ret;
    }

    s_pcmtest_session.active = false;
    printf("pcmtest stopped\n");
    return 0;
}

static int _pcmtest_status(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    printf("pcmtest active=%u last_event=%s last_reason=%d\n",
           s_pcmtest_session.active ? 1U : 0U,
           _pcmtest_event_name(s_pcmtest_session.last_event),
           s_pcmtest_session.last_reason);
    _pcmtest_dump_config(&s_pcmtest_session.last_config);
    return 0;
}

static int _pcmtest_local(int argc, char **argv)
{
    uint32_t tone_id = TONE_ID_0;
    char *url;
    int ret;

    if (argc > 1) {
        return pcmtest_cmd_help(argc, argv);
    }

    if (argc == 1 && _pcmtest_parse_u32(argv[0], &tone_id) != 0) {
        printf("invalid tone id: %s\n", argv[0]);
        return -1;
    }

    url = app_tone_get_url((uint16_t)tone_id);
    if (url == NULL) {
        printf("tone url not found: %u\n", (unsigned int)tone_id);
        return -1;
    }

    ret = player_mgr_play(LOCAL, url, 0);
    printf("trigger LOCAL tone id=%u ret=%d url=%s\n",
           (unsigned int)tone_id,
           ret,
           url);
    return ret;
}

static int _pcmtest_content(int argc, char **argv)
{
    const char *url = NULL;
    int ret;

    if (argc > 1) {
        return pcmtest_cmd_help(argc, argv);
    }

    if (argc == 1) {
        url = argv[0];
    } else {
        url = app_tone_get_url(TONE_ID_0);
    }

    if (url == NULL) {
        printf("content url is empty\n");
        return -1;
    }

    ret = player_mgr_play(CONTENT, url, 0);
    printf("trigger CONTENT ret=%d url=%s\n", ret, url);
    return ret;
}

static const struct listen_cmd_t g_pcmtest_cmds[] = {
    {"start", _pcmtest_start, "start [addr] [size] [sample_rate] [frame_bytes] [loop]"},
    {"stop", _pcmtest_stop, "stop flash pcm playback"},
    {"status", _pcmtest_status, "show current pcmtest session status"},
    {"local", _pcmtest_local, "play LOCAL tone, ex: pcmtest local [tone_id]"},
    {"content", _pcmtest_content, "play CONTENT url, ex: pcmtest content [url]"},
    {"help", pcmtest_cmd_help, "show help"},
};

static int pcmtest_cmd_help(int argc, char **argv)
{
    size_t i;

    (void)argc;
    (void)argv;

    printf("PCM validation commands:\n");
    printf("-----------------------------------\n");
    for (i = 0; i < (sizeof(g_pcmtest_cmds) / sizeof(g_pcmtest_cmds[0])); ++i) {
        if (g_pcmtest_cmds[i].help != NULL) {
            printf("%-10s\t:\t%s\n", g_pcmtest_cmds[i].name, g_pcmtest_cmds[i].help);
        }
    }

    printf("\nExamples:\n");
    printf("  pcmtest start 0x32000000 0x8000 16000 320 1\n");
    printf("  pcmtest local 0\n");
    printf("  pcmtest content\n");
    return 0;
}

static int pcmtest_cmd_handler(int argc, char **argv)
{
    size_t i;

    if (argc == 1) {
        return pcmtest_cmd_help(argc, argv);
    }

    for (i = 0; i < (sizeof(g_pcmtest_cmds) / sizeof(g_pcmtest_cmds[0])); ++i) {
        if (strcmp(g_pcmtest_cmds[i].name, argv[1]) == 0) {
            return g_pcmtest_cmds[i].exec(argc - 2, argv + 2);
        }
    }

    printf("unknown command: %s\n", argv[1]);
    return pcmtest_cmd_help(argc, argv);
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 pcmtest,
                 pcmtest_cmd_handler,
                 PCM flash validation commands);
