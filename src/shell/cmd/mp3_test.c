#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shell.h"
#include "cmd.h"
#include "lisa_mem.h"
#include "evs_utils.h"
#include "pdk_player_comm.h"

#define CUSTOMER_MP3_URL_HTTP  "http://test-qiniu-oss1.phone580.net/fzs-box/rk3308ota/music/yiqiannianyihou.mp3"
#define CUSTOMER_MP3_URL_HTTPS "https://test-qiniu-oss1.phone580.net/fzs-box/rk3308ota/music/yiqiannianyihou.mp3"
#define CUSTOMER_WEAK_MP3_URL_HTTP "http://10.43.139.195:8080/yiqiannianyihou.mp3"

struct mp3test_play_request {
    struct pdk_msg_audio_item *items;
    int count;
};

static int mp3test_play_runnable(void *arg)
{
    struct mp3test_play_request *req = (struct mp3test_play_request *)arg;
    player_cmd_t cmd = {0};

    if (req == NULL) {
        return 0;
    }

    if (req->items == NULL || req->count <= 0) {
        lisa_mem_free(req->items);
        lisa_mem_free(req);
        return 0;
    }

    printf("mp3test play url: %s, count: %d\n", req->items[0].url, req->count);
    cmd.cmd = PLAYER_CMD_PLAY_ARRAY;
    cmd.playlist.items = req->items;
    cmd.playlist.count = req->count;
    if (pdk_player_send_cmd(&cmd) != 0) {
        printf("mp3test send play cmd failed\n");
        lisa_mem_free(req->items);
    }

    lisa_mem_free(req);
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

static int mp3test_is_count_arg(const char *arg)
{
    int i;

    if (arg == NULL || arg[0] == '\0') {
        return 0;
    }

    for (i = 0; arg[i] != '\0'; i++) {
        if (arg[i] < '0' || arg[i] > '9') {
            return 0;
        }
    }

    return 1;
}

static int mp3test_parse_count(const char *arg, int *count)
{
    char *end = NULL;
    long value;

    if (arg == NULL || count == NULL) {
        return -1;
    }

    value = strtol(arg, &end, 10);
    if (end == arg || *end != '\0' || value <= 0 || value > MAX_PLAYLIST_SIZE) {
        printf("mp3test invalid count: %s, valid range: 1-%d\n", arg, MAX_PLAYLIST_SIZE);
        return -1;
    }

    *count = (int)value;
    return 0;
}

static int mp3test_get_count_arg(int argc, char **argv, int index, int *count)
{
    *count = 1;
    if (argc <= index) {
        return 0;
    }

    return mp3test_parse_count(argv[index], count);
}

static void mp3test_fill_item(struct pdk_msg_audio_item *item, const char *url, int index)
{
    int ret;

    item->playable = 1;
    ret = snprintf(item->name, sizeof(item->name), "mp3test-%d", index + 1);
    if (ret >= (int)sizeof(item->name)) {
        printf("mp3test name truncated: %d\n", ret);
    }

    ret = snprintf(item->url, sizeof(item->url), "%s", url);
    if (ret >= (int)sizeof(item->url)) {
        printf("mp3test url truncated: %d\n", ret);
    }
}

static int mp3test_start_with_url(const char *url, int count)
{
    struct mp3test_play_request *req;
    struct pdk_msg_audio_item *items;
    int i;

    if (url == NULL || url[0] == '\0') {
        printf("mp3test invalid url\n");
        return -1;
    }

    if (count <= 0 || count > MAX_PLAYLIST_SIZE) {
        printf("mp3test invalid count: %d, valid range: 1-%d\n", count, MAX_PLAYLIST_SIZE);
        return -1;
    }

    req = lisa_mem_calloc(1, sizeof(*req));
    if (req == NULL) {
        printf("mp3test alloc request failed\n");
        return -1;
    }

    items = lisa_mem_calloc((size_t)count, sizeof(*items));
    if (items == NULL) {
        lisa_mem_free(req);
        printf("mp3test alloc playlist item failed\n");
        return -1;
    }

    for (i = 0; i < count; i++) {
        mp3test_fill_item(&items[i], url, i);
    }

    req->items = items;
    req->count = count;
    if (evs_handler_post_runnable(mp3test_play_runnable, req) != 0) {
        lisa_mem_free(items);
        lisa_mem_free(req);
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
    printf("mp3test <count>         : play customer mp3 url(http) count times\n");
    printf("mp3test customer        : play customer mp3 url(http)\n");
    printf("mp3test customer <count>: play customer mp3 url(http) count times\n");
    printf("mp3test http [count]    : play customer mp3 url(http)\n");
    printf("mp3test https [count]   : play customer mp3 url(https)\n");
    printf("mp3test weak [count]    : play weak network mp3 url(http)\n");
    printf("mp3test play [count]    : play default mp3 url count times\n");
    printf("mp3test play <url> [count]: play target mp3 url\n");
    printf("mp3test stop            : stop current cloud playback\n");
    printf("mp3test pause           : pause current cloud playback\n");
    printf("mp3test resume          : resume current cloud playback\n");
    printf("count range             : 1-%d\n", MAX_PLAYLIST_SIZE);
    printf("default http url        : %s\n", CUSTOMER_MP3_URL_HTTP);
    printf("default https url       : %s\n", CUSTOMER_MP3_URL_HTTPS);
    return 0;
}

static int mp3test_cmd_handler(int argc, char **argv)
{
    int count = 1;

    if (argc <= 1) {
        return mp3test_start_with_url(CUSTOMER_MP3_URL_HTTP, count);
    }

    if (mp3test_is_count_arg(argv[1])) {
        if (mp3test_parse_count(argv[1], &count) != 0) {
            return -1;
        }
        return mp3test_start_with_url(CUSTOMER_MP3_URL_HTTP, count);
    }

    if (strcmp(argv[1], "customer") == 0) {
        if (mp3test_get_count_arg(argc, argv, 2, &count) != 0) {
            return -1;
        }
        return mp3test_start_with_url(CUSTOMER_MP3_URL_HTTP, count);
    }

    if (strcmp(argv[1], "http") == 0) {
        if (mp3test_get_count_arg(argc, argv, 2, &count) != 0) {
            return -1;
        }
        return mp3test_start_with_url(CUSTOMER_MP3_URL_HTTP, count);
    }

    if (strcmp(argv[1], "https") == 0) {
        if (mp3test_get_count_arg(argc, argv, 2, &count) != 0) {
            return -1;
        }
        return mp3test_start_with_url(CUSTOMER_MP3_URL_HTTPS, count);
    }

    if (strcmp(argv[1], "weak") == 0) {
        if (mp3test_get_count_arg(argc, argv, 2, &count) != 0) {
            return -1;
        }
        return mp3test_start_with_url(CUSTOMER_WEAK_MP3_URL_HTTP, count);
    }

    if (strcmp(argv[1], "play") == 0) {
        if (argc <= 2) {
            return mp3test_start_with_url(CUSTOMER_MP3_URL_HTTP, count);
        }
        if (mp3test_is_count_arg(argv[2])) {
            if (mp3test_parse_count(argv[2], &count) != 0) {
                return -1;
            }
            return mp3test_start_with_url(CUSTOMER_MP3_URL_HTTP, count);
        }
        if (mp3test_get_count_arg(argc, argv, 3, &count) != 0) {
            return -1;
        }
        return mp3test_start_with_url(argv[2], count);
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
