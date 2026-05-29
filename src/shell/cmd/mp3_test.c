#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "shell.h"
#include "cmd.h"
#include "lisa_mem.h"
#include "evs_utils.h"
#include "pdk_player_comm.h"

#define CUSTOMER_MP3_URL_HTTP  "http://test-qiniu-oss1.phone580.net/fzs-box/rk3308ota/music/yiqiannianyihou.mp3"
#define CUSTOMER_MP3_URL_HTTPS "https://test-qiniu-oss1.phone580.net/fzs-box/rk3308ota/music/yiqiannianyihou.mp3"
#define CUSTOMER_WEAK_MP3_URL_HTTP "http://10.43.139.195:8080/yiqiannianyihou.mp3"
static int mp3test_play_runnable(void *arg)
{
    struct pdk_msg_audio_item *item = (struct pdk_msg_audio_item *)arg;
    player_cmd_t cmd = {0};

    if (item != NULL) {
        printf("mp3test play url: %s\n", item->url);
        cmd.cmd = PLAYER_CMD_PLAY_ARRAY;
        cmd.playlist.items = item;
        cmd.playlist.count = 1;
        if (pdk_player_send_cmd(&cmd) != 0) {
            printf("mp3test send play cmd failed\n");
            lisa_mem_free(item);
        }
    }

    return 0;
}

static int mp3test_stop_runnable(void *arg)
{
    player_cmd_t cmd = {.cmd = PLAYER_CMD_STOP_MUSIC};

    (void)arg;
    return pdk_player_send_cmd(&cmd);
}

static int mp3test_pause_runnable(void *arg)
{
    player_cmd_t cmd = {.cmd = PLAYER_CMD_MUSIC_PAUSE};

    (void)arg;
    return pdk_player_send_cmd(&cmd);
}

static int mp3test_resume_runnable(void *arg)
{
    player_cmd_t cmd = {.cmd = PLAYER_CMD_MUSIC_RESUME};

    (void)arg;
    return pdk_player_send_cmd(&cmd);
}

static int mp3test_start_with_url(const char *url)
{
    struct pdk_msg_audio_item *item;
    int ret;

    if (url == NULL || url[0] == '\0') {
        printf("mp3test invalid url\n");
        return -1;
    }

    item = lisa_mem_calloc(1, sizeof(*item));
    if (item == NULL) {
        printf("mp3test alloc playlist item failed\n");
        return -1;
    }

    item->playable = 1;
    ret = snprintf(item->name, sizeof(item->name), "%s", "mp3test");
    if (ret >= (int)sizeof(item->name)) {
        printf("mp3test name truncated: %d\n", ret);
    }

    ret = snprintf(item->url, sizeof(item->url), "%s", url);
    if (ret >= (int)sizeof(item->url)) {
        printf("mp3test url truncated: %d\n", ret);
    }

    if (evs_handler_post_runnable(mp3test_play_runnable, item) != 0) {
        lisa_mem_free(item);
        printf("mp3test post play runnable failed\n");
        return -1;
    }

    return 0;
}

static int mp3test_help(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    printf("mp3test                 : play customer mp3 url(http)\n");
    printf("mp3test customer        : play customer mp3 url(http)\n");
    printf("mp3test http            : play customer mp3 url(http)\n");
    printf("mp3test https           : play customer mp3 url(https)\n");
    printf("mp3test play <url>      : play target mp3 url\n");
    printf("mp3test stop            : stop current cloud playback\n");
    printf("mp3test pause           : pause current cloud playback\n");
    printf("mp3test resume          : resume current cloud playback\n");
    printf("default http url        : %s\n", CUSTOMER_MP3_URL_HTTP);
    printf("default https url       : %s\n", CUSTOMER_MP3_URL_HTTPS);
    return 0;
}

static int mp3test_cmd_handler(int argc, char **argv)
{
    if (argc <= 1) {
        return mp3test_start_with_url(CUSTOMER_MP3_URL_HTTP);
    }

    if (strcmp(argv[1], "customer") == 0) {
        return mp3test_start_with_url(CUSTOMER_MP3_URL_HTTP);
    }

    if (strcmp(argv[1], "http") == 0) {
        return mp3test_start_with_url(CUSTOMER_MP3_URL_HTTP);
    }

    if (strcmp(argv[1], "https") == 0) {
        return mp3test_start_with_url(CUSTOMER_MP3_URL_HTTPS);
    }

        if (strcmp(argv[1], "weak") == 0) {
        return mp3test_start_with_url(CUSTOMER_WEAK_MP3_URL_HTTP);
    }

    if (strcmp(argv[1], "play") == 0) {
        if (argc <= 2) {
            return mp3test_start_with_url(CUSTOMER_MP3_URL_HTTP);
        }
        return mp3test_start_with_url(argv[2]);
    }

    if (strcmp(argv[1], "stop") == 0) {
        return evs_handler_post_runnable(mp3test_stop_runnable, NULL);
    }

    if (strcmp(argv[1], "pause") == 0) {
        return evs_handler_post_runnable(mp3test_pause_runnable, NULL);
    }

    if (strcmp(argv[1], "resume") == 0) {
        return evs_handler_post_runnable(mp3test_resume_runnable, NULL);
    }

    return mp3test_help(argc, argv);
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 mp3test, mp3test_cmd_handler, customer mp3 playback test);
