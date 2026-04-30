#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "cmd.h"
#include "lisa_http.h"
#include "shell.h"
#include "task.h"

#define SPEEDTEST_URL_1M       "http://47.107.81.30:80/test_1M.bin"
#define SPEEDTEST_URL_5M       "http://47.107.81.30:80/test_5M.bin"
#define SPEEDTEST_URL_CUSTOMER "http://test-qiniu-oss1.phone580.net/fzs-box/rk3308ota/music/yiqiannianyihou.mp3"
#define SPEEDTEST_TIMEOUT_MS   180000U

typedef struct {
    uint64_t start_ms;
    uint64_t last_print_ms;
    uint32_t total_bytes;
    uint32_t last_bytes;
    uint32_t chunk_count;
} speedtest_ctx_t;

static uint64_t speedtest_get_tick_ms(void)
{
    return (uint64_t)xTaskGetTickCount() * portTICK_PERIOD_MS;
}

static void speedtest_on_data(lisa_http_data_t *data)
{
    speedtest_ctx_t *ctx;
    uint64_t now_ms;
    uint64_t elapsed_ms;
    uint64_t interval_ms;
    uint32_t interval_bytes;

    if (data == NULL || data->user == NULL || data->len <= 0) {
        return;
    }

    ctx = (speedtest_ctx_t *)data->user;
    ctx->total_bytes += (uint32_t)data->len;
    ctx->chunk_count++;

    now_ms = speedtest_get_tick_ms();
    elapsed_ms = now_ms - ctx->start_ms;
    interval_ms = now_ms - ctx->last_print_ms;
    if (interval_ms < 1000U) {
        return;
    }

    interval_bytes = ctx->total_bytes - ctx->last_bytes;
    printf("[speedtest] %llums total=%uB instant=%uB/s avg=%uB/s chunks=%u\n",
           (unsigned long long)elapsed_ms,
           (unsigned int)ctx->total_bytes,
           (unsigned int)((interval_bytes * 1000ULL) / interval_ms),
           (unsigned int)((ctx->total_bytes * 1000ULL) / elapsed_ms),
           (unsigned int)ctx->chunk_count);

    ctx->last_print_ms = now_ms;
    ctx->last_bytes = ctx->total_bytes;
}

static int speedtest_run(const char *url)
{
    lisa_http_t *http;
    lisa_http_err_e ret;
    lisa_http_request_t req = {0};
    speedtest_ctx_t ctx = {0};
    uint64_t elapsed_ms;

    if (url == NULL || url[0] == '\0') {
        printf("speedtest invalid url\n");
        return -1;
    }

    ctx.start_ms = speedtest_get_tick_ms();
    ctx.last_print_ms = ctx.start_ms;

    req.method = LISA_HTTP_GET;
    req.url = (uint8_t *)url;
    req.timeout = SPEEDTEST_TIMEOUT_MS;
    req.user = &ctx;
    req.on_data = speedtest_on_data;

    // printf("speedtest disconnect cloud websocket before download\n");
    // if (pdk_cloud_disconnect() != 0) {
    //     printf("speedtest cloud disconnect returned error, continue anyway\n");
    // }

    printf("speedtest start: %s\n", url);
    http = lisa_http_init(&req);
    if (http == NULL) {
        printf("speedtest init failed\n");
        return -1;
    }

    ret = lisa_http_download(http);
    elapsed_ms = speedtest_get_tick_ms() - ctx.start_ms;

    printf("speedtest result: ret=%d total=%uB time=%llums avg=%uB/s chunks=%u\n",
           (int)ret,
           (unsigned int)ctx.total_bytes,
           (unsigned long long)elapsed_ms,
           (unsigned int)((elapsed_ms > 0U) ? ((ctx.total_bytes * 1000ULL) / elapsed_ms) : 0U),
           (unsigned int)ctx.chunk_count);

    (void)lisa_http_cleanup(http);
    return (ret == LISA_HTTP_OK) ? 0 : -1;
}

static int speedtest_help(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    printf("speedtest                 : download 1M test file\n");
    printf("speedtest 1m              : download 1M test file\n");
    printf("speedtest 5m              : download 5M test file\n");
    printf("speedtest customer        : download customer mp3 url\n");
    printf("speedtest start <url>     : download target url\n");
    printf("default 1M url            : %s\n", SPEEDTEST_URL_1M);
    printf("default 5M url            : %s\n", SPEEDTEST_URL_5M);
    return 0;
}

static int speedtest_cmd_handler(int argc, char **argv)
{
    if (argc <= 1) {
        return speedtest_run(SPEEDTEST_URL_1M);
    }

    if (strcmp(argv[1], "1m") == 0) {
        return speedtest_run(SPEEDTEST_URL_1M);
    }

    if (strcmp(argv[1], "5m") == 0) {
        return speedtest_run(SPEEDTEST_URL_5M);
    }

    if (strcmp(argv[1], "customer") == 0) {
        return speedtest_run(SPEEDTEST_URL_CUSTOMER);
    }

    if (strcmp(argv[1], "start") == 0) {
        if (argc <= 2) {
            return speedtest_run(SPEEDTEST_URL_1M);
        }
        return speedtest_run(argv[2]);
    }

    return speedtest_help(argc, argv);
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 speedtest, speedtest_cmd_handler, http download speed test);
