#include "tone_update.h"

#include <errno.h>
#include <stdbool.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TAG "tone.update.svc"

static void tone_corehttp_log_error(const char *fmt, ...);
static void tone_corehttp_log_warn(const char *fmt, ...);

#define HTTP_DO_NOT_USE_CUSTOM_CONFIG
#define HTTP_RECV_RETRY_TIMEOUT_MS    (60000U)
#define HTTP_SEND_RETRY_TIMEOUT_MS    (60000U)
#define LogError(message)             tone_corehttp_log_error message
#define LogWarn(message)              tone_corehttp_log_warn message
#define LogInfo(message)
#define LogDebug(message)

#include "app_datas.h"
#include "async_task.h"
#include "core_http_client.h"
#include "lisa_device.h"
/* lwIP remaps read/write with macros; keep lisa_flash ahead of socket headers. */
#include "lisa_flash.h"
#include "lisa_log.h"
#include "lisa_mem.h"
#include "lisa_time.h"
#include "mbedtls/md5.h"
#include "tone_update_api.h"
#include "voice_cloud.h"

#include <lwip/netdb.h>
#include <lwip/sockets.h>

#define TONE_FLASH_BASE_ADDR          (0x30000000U)
#define TONE_UPDATE_HTTP_TIMEOUT_SEC  (60U)
#define TONE_UPDATE_HTTP_READ_CHUNK   (4096U)
#define TONE_UPDATE_TASK_STACK_SIZE   (4096U)
#define TONE_UPDATE_TASK_PRIORITY     (8U)
#define TONE_UPDATE_AUTH_URL_DEFAULT  "http://api.listenai.com"
#define TONE_UPDATE_AUTH_URL_STAGING  "http://staging-api.listenai.com"
#define TONE_UPDATE_COREHTTP_HOST_MAX           (128U)
#define TONE_UPDATE_COREHTTP_HOST_HEADER_MAX    (160U)
#define TONE_UPDATE_COREHTTP_PATH_MAX           (384U)
#define TONE_UPDATE_COREHTTP_MANIFEST_HDR_BUF   (1024U)
#define TONE_UPDATE_COREHTTP_MANIFEST_RESP_BUF  (4096U)
#define TONE_UPDATE_COREHTTP_DOWNLOAD_HDR_BUF   (512U)
#define TONE_UPDATE_COREHTTP_DOWNLOAD_RESP_BUF  (HTTP_MAX_RESPONSE_HEADERS_SIZE_BYTES + TONE_UPDATE_HTTP_READ_CHUNK)

struct NetworkContext {
    int socket_fd;
    uint32_t timeout_ms;
};

typedef struct {
    tone_cloud_desc_t cloud_desc;
    char api_url[160];
} tone_update_task_ctx_t;

typedef struct {
    char host[TONE_UPDATE_COREHTTP_HOST_MAX];
    char host_header[TONE_UPDATE_COREHTTP_HOST_HEADER_MAX];
    char path[TONE_UPDATE_COREHTTP_PATH_MAX];
    uint16_t port;
} tone_corehttp_url_t;

static async_task_t *s_tone_update_task = NULL;
static char s_tone_update_auth_value[768];

static uint32_t tone_update_align_up(uint32_t value, uint32_t align);
static uint32_t tone_update_addr_to_offset(uint32_t addr);

static void tone_corehttp_log_error(const char *fmt, ...)
{
    char buf[256];
    va_list ap;

    if (fmt == NULL) {
        return;
    }

    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    LOGE("%s", buf);
}

static void tone_corehttp_log_warn(const char *fmt, ...)
{
    char buf[256];
    va_list ap;

    if (fmt == NULL) {
        return;
    }

    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    LOGW("%s", buf);
}

static uint32_t tone_corehttp_get_time_ms(void)
{
    return (uint32_t)lisa_os_get_tick_ms();
}

static int tone_corehttp_parse_url(const char *url, tone_corehttp_url_t *out)
{
    static const char prefix[] = "http://";
    const char *host_start;
    const char *path_start;
    const char *port_sep;
    size_t host_len;
    size_t path_len;

    if (url == NULL || out == NULL) {
        return -1;
    }

    if (strncmp(url, prefix, sizeof(prefix) - 1U) != 0) {
        LOGE("unsupported tone update url scheme: %s", url);
        return -1;
    }

    host_start = url + sizeof(prefix) - 1U;
    path_start = strchr(host_start, '/');
    if (path_start == NULL || path_start == host_start) {
        LOGE("invalid tone update url path: %s", url);
        return -1;
    }

    port_sep = NULL;
    for (const char *p = host_start; p < path_start; ++p) {
        if (*p == ':') {
            port_sep = p;
            break;
        }
    }

    memset(out, 0, sizeof(*out));

    if (port_sep != NULL) {
        char port_buf[8];
        char *end_ptr = NULL;
        unsigned long port;
        size_t port_len = (size_t)(path_start - port_sep - 1);

        host_len = (size_t)(port_sep - host_start);
        if (port_len == 0U || port_len >= sizeof(port_buf)) {
            LOGE("invalid tone update url port: %s", url);
            return -1;
        }
        memcpy(port_buf, port_sep + 1, port_len);
        port_buf[port_len] = '\0';
        port = strtoul(port_buf, &end_ptr, 10);
        if (end_ptr == NULL || *end_ptr != '\0' || port == 0UL || port > 65535UL) {
            LOGE("invalid tone update url port value: %s", url);
            return -1;
        }
        out->port = (uint16_t)port;
    } else {
        host_len = (size_t)(path_start - host_start);
        out->port = 80U;
    }

    path_len = strlen(path_start);
    if (host_len == 0U || host_len >= sizeof(out->host) || path_len == 0U || path_len >= sizeof(out->path)) {
        LOGE("tone update url is too long: %s", url);
        return -1;
    }

    memcpy(out->host, host_start, host_len);
    out->host[host_len] = '\0';
    memcpy(out->path, path_start, path_len);
    out->path[path_len] = '\0';

    if (out->port == 80U) {
        if (snprintf(out->host_header, sizeof(out->host_header), "%s", out->host) >= (int)sizeof(out->host_header)) {
            LOGE("tone update host header is too long");
            return -1;
        }
    } else if (snprintf(out->host_header, sizeof(out->host_header), "%s:%u", out->host, (unsigned int)out->port) >=
               (int)sizeof(out->host_header)) {
        LOGE("tone update host header with port is too long");
        return -1;
    }

    return 0;
}

static int tone_corehttp_set_socket_timeout(int socket_fd, uint32_t timeout_ms)
{
    struct timeval timeout = {0};

    timeout.tv_sec = (long)(timeout_ms / 1000U);
    timeout.tv_usec = (long)((timeout_ms % 1000U) * 1000U);

    if (setsockopt(socket_fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) != 0) {
        LOGE("set tone update recv timeout failed, errno=%d", errno);
        return -1;
    }

    if (setsockopt(socket_fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) != 0) {
        LOGE("set tone update send timeout failed, errno=%d", errno);
        return -1;
    }

    return 0;
}

static int tone_corehttp_connect(const tone_corehttp_url_t *url, NetworkContext_t *ctx)
{
    struct addrinfo hints;
    struct addrinfo *result = NULL;
    struct addrinfo *addr = NULL;
    char service[8];
    int socket_fd = -1;
    int ret;

    if (url == NULL || ctx == NULL) {
        return -1;
    }

    memset(ctx, 0, sizeof(*ctx));
    ctx->socket_fd = -1;
    ctx->timeout_ms = TONE_UPDATE_HTTP_TIMEOUT_SEC * 1000U;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    snprintf(service, sizeof(service), "%u", (unsigned int)url->port);
    ret = getaddrinfo(url->host, service, &hints, &result);
    if (ret != 0 || result == NULL) {
        LOGE("resolve tone update host failed, host=%s, ret=%d", url->host, ret);
        return -1;
    }

    for (addr = result; addr != NULL; addr = addr->ai_next) {
        socket_fd = socket(addr->ai_family, addr->ai_socktype, addr->ai_protocol);
        if (socket_fd < 0) {
            LOGW("create tone update socket failed, errno=%d", errno);
            continue;
        }

        if (tone_corehttp_set_socket_timeout(socket_fd, ctx->timeout_ms) != 0) {
            closesocket(socket_fd);
            socket_fd = -1;
            continue;
        }

        if (connect(socket_fd, addr->ai_addr, addr->ai_addrlen) == 0) {
            ctx->socket_fd = socket_fd;
            break;
        }

        LOGW("connect tone update host failed, host=%s, port=%u, errno=%d",
             url->host,
             (unsigned int)url->port,
             errno);
        closesocket(socket_fd);
        socket_fd = -1;
    }

    freeaddrinfo(result);

    if (ctx->socket_fd < 0) {
        return -1;
    }

    return 0;
}

static void tone_corehttp_disconnect(NetworkContext_t *ctx)
{
    if (ctx != NULL && ctx->socket_fd >= 0) {
        closesocket(ctx->socket_fd);
        ctx->socket_fd = -1;
    }
}

static int32_t tone_corehttp_transport_send(NetworkContext_t *ctx, const void *buf, size_t len)
{
    int ret;

    if (ctx == NULL || ctx->socket_fd < 0 || buf == NULL) {
        return -1;
    }

    ret = send(ctx->socket_fd, buf, len, 0);
    if (ret < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == ETIMEDOUT || errno == EINTR) {
            return 0;
        }
        LOGE("tone corehttp send failed, errno=%d, len=%u", errno, (unsigned int)len);
    }
    return ret;
}

static int32_t tone_corehttp_transport_recv(NetworkContext_t *ctx, void *buf, size_t len)
{
    int ret;

    if (ctx == NULL || ctx->socket_fd < 0 || buf == NULL) {
        return -1;
    }

    ret = recv(ctx->socket_fd, buf, len, 0);
    if (ret < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == ETIMEDOUT || errno == EINTR) {
            return 0;
        }
        LOGE("tone corehttp recv failed, errno=%d, len=%u", errno, (unsigned int)len);
    }
    return ret;
}

static int tone_corehttp_init_request(HTTPRequestHeaders_t *request_headers,
                                      uint8_t *header_buf,
                                      size_t header_buf_size,
                                      const tone_corehttp_url_t *url,
                                      const char *method,
                                      size_t method_len)
{
    HTTPRequestInfo_t request_info = {0};
    HTTPStatus_t http_status;

    if (request_headers == NULL || header_buf == NULL || url == NULL || method == NULL) {
        return -1;
    }

    memset(request_headers, 0, sizeof(*request_headers));
    request_headers->pBuffer = header_buf;
    request_headers->bufferLen = header_buf_size;

    request_info.pMethod = method;
    request_info.methodLen = method_len;
    request_info.pPath = url->path;
    request_info.pathLen = strlen(url->path);
    request_info.pHost = url->host_header;
    request_info.hostLen = strlen(url->host_header);

    http_status = HTTPClient_InitializeRequestHeaders(request_headers, &request_info);
    if (http_status != HTTPSuccess) {
        LOGE("init tone update request headers failed, status=%s", HTTPClient_strerror(http_status));
        return -1;
    }

    return 0;
}

static int tone_update_manifest_response_body(const HTTPResponse_t *response, char **out_body, uint32_t *out_len)
{
    char *body;

    if (response == NULL || out_body == NULL || out_len == NULL || response->pBody == NULL || response->bodyLen == 0U) {
        return -1;
    }

    body = lisa_mem_calloc(1, response->bodyLen + 1U);
    if (body == NULL) {
        return -1;
    }

    memcpy(body, response->pBody, response->bodyLen);
    body[response->bodyLen] = '\0';
    *out_body = body;
    *out_len = (uint32_t)response->bodyLen;
    return 0;
}

static int tone_update_download_write_chunk(lisa_device_t *flash,
                                            uint32_t temp_addr,
                                            uint32_t write_block,
                                            uint32_t erase_value,
                                            uint8_t *write_buf,
                                            uint32_t write_buf_capacity,
                                            uint32_t *flash_written,
                                            uint32_t *pending_len,
                                            const uint8_t *chunk,
                                            uint32_t chunk_len)
{
    uint32_t consumed = 0U;

    if (flash == NULL || write_buf == NULL || flash_written == NULL || pending_len == NULL || chunk == NULL) {
        return -1;
    }

    while (consumed < chunk_len) {
        uint32_t copy_len = chunk_len - consumed;
        uint32_t flush_len;

        if (copy_len > (write_buf_capacity - *pending_len)) {
            copy_len = write_buf_capacity - *pending_len;
        }

        memcpy(write_buf + *pending_len, chunk + consumed, copy_len);
        *pending_len += copy_len;
        consumed += copy_len;

        flush_len = *pending_len - (*pending_len % write_block);
        if (flush_len == 0U) {
            continue;
        }

        if (lisa_flash_write(flash, tone_update_addr_to_offset(temp_addr + *flash_written), write_buf, flush_len) != 0) {
            LOGE("write tone temp chunk failed, flash_written=%u, flush_len=%u", *flash_written, flush_len);
            return -1;
        }

        *flash_written += flush_len;
        *pending_len -= flush_len;
        if (*pending_len > 0U) {
            memmove(write_buf, write_buf + flush_len, *pending_len);
        }
        memset(write_buf + *pending_len, (int)erase_value, write_buf_capacity - *pending_len);
    }

    return 0;
}

static int tone_update_download_finish_write(lisa_device_t *flash,
                                             uint32_t temp_addr,
                                             uint32_t write_block,
                                             uint32_t erase_value,
                                             uint8_t *write_buf,
                                             uint32_t *flash_written,
                                             uint32_t pending_len)
{
    uint32_t write_len;

    if (pending_len == 0U) {
        return 0;
    }

    write_len = tone_update_align_up(pending_len, write_block);
    memset(write_buf + pending_len, (int)erase_value, write_len - pending_len);
    if (lisa_flash_write(flash, tone_update_addr_to_offset(temp_addr + *flash_written), write_buf, write_len) != 0) {
        LOGE("write tone temp tail failed, flash_written=%u, write_len=%u", *flash_written, write_len);
        return -1;
    }

    *flash_written += write_len;
    return 0;
}

static int tone_update_post_manifest(const char *api_url,
                                     const char *body,
                                     tone_update_api_response_t *out_resp)
{
    tone_corehttp_url_t url;
    NetworkContext_t network_ctx;
    TransportInterface_t transport = {0};
    HTTPRequestHeaders_t request_headers;
    HTTPResponse_t response = {0};
    uint8_t *header_buf = NULL;
    uint8_t *response_buf = NULL;
    char *resp_body = NULL;
    uint32_t resp_len = 0U;
    HTTPStatus_t http_status;
    const char *token;
    int ret = -1;

    if (api_url == NULL || body == NULL || out_resp == NULL) {
        return -1;
    }

    memset(&network_ctx, 0, sizeof(network_ctx));
    network_ctx.socket_fd = -1;

    if (tone_corehttp_parse_url(api_url, &url) != 0) {
        return -1;
    }

    token = (const char *)voice_token_get();
    if (token == NULL || token[0] == '\0') {
        LOGE("jwt token is empty");
        return -1;
    }

    if (snprintf(s_tone_update_auth_value, sizeof(s_tone_update_auth_value), "Bearer %s", token) >=
        (int)sizeof(s_tone_update_auth_value)) {
        LOGE("tone update authorization header is too long");
        return -1;
    }

    header_buf = lisa_mem_alloc(TONE_UPDATE_COREHTTP_MANIFEST_HDR_BUF);
    response_buf = lisa_mem_alloc(TONE_UPDATE_COREHTTP_MANIFEST_RESP_BUF);
    if (header_buf == NULL || response_buf == NULL) {
        goto out;
    }

    if (tone_corehttp_connect(&url, &network_ctx) != 0) {
        goto out;
    }

    transport.send = tone_corehttp_transport_send;
    transport.recv = tone_corehttp_transport_recv;
    transport.pNetworkContext = &network_ctx;

    if (tone_corehttp_init_request(&request_headers,
                                   header_buf,
                                   TONE_UPDATE_COREHTTP_MANIFEST_HDR_BUF,
                                   &url,
                                   HTTP_METHOD_POST,
                                   sizeof(HTTP_METHOD_POST) - 1U) != 0) {
        goto out;
    }

    http_status = HTTPClient_AddHeader(&request_headers,
                                       "Content-Type",
                                       sizeof("Content-Type") - 1U,
                                       "application/json",
                                       sizeof("application/json") - 1U);
    if (http_status != HTTPSuccess) {
        LOGE("add tone update content-type header failed, status=%s", HTTPClient_strerror(http_status));
        goto out;
    }

    http_status = HTTPClient_AddHeader(&request_headers,
                                       "Authorization",
                                       sizeof("Authorization") - 1U,
                                       s_tone_update_auth_value,
                                       strlen(s_tone_update_auth_value));
    if (http_status != HTTPSuccess) {
        LOGE("add tone update authorization header failed, status=%s", HTTPClient_strerror(http_status));
        goto out;
    }

    response.pBuffer = response_buf;
    response.bufferLen = TONE_UPDATE_COREHTTP_MANIFEST_RESP_BUF;
    response.getTime = tone_corehttp_get_time_ms;

    LOGI("tone update url: %s", api_url);
    LOGI("tone update auth token length: %u", (uint32_t)strlen(token));
    LOGI("tone update body: %s", body);

    http_status = HTTPClient_Send(&transport,
                                  &request_headers,
                                  (const uint8_t *)body,
                                  strlen(body),
                                  &response,
                                  0U);
    if (http_status != HTTPSuccess) {
        LOGE("tone corehttp manifest request failed, status=%s", HTTPClient_strerror(http_status));
        goto out;
    }

    if (response.pBody == NULL || response.bodyLen == 0U) {
        LOGE("tone-bin api response body is empty, status=%u", response.statusCode);
        goto out;
    }

    if (tone_update_manifest_response_body(&response, &resp_body, &resp_len) != 0) {
        LOGE("copy tone-bin api response body failed");
        goto out;
    }

    LOGI("tone-bin api status=%u body=%s", response.statusCode, resp_body);

    if (response.statusCode != 200U) {
        goto out;
    }

    if (tone_update_api_parse_response(resp_body, resp_len, out_resp) != 0) {
        LOGE("parse tone-bin api response failed");
        goto out;
    }

    ret = 0;

out:
    tone_corehttp_disconnect(&network_ctx);
    if (header_buf != NULL) {
        lisa_mem_free(header_buf);
    }
    if (response_buf != NULL) {
        lisa_mem_free(response_buf);
    }
    if (resp_body != NULL) {
        lisa_mem_free(resp_body);
    }
    return ret;
}

static uint32_t tone_update_align_up(uint32_t value, uint32_t align)
{
    if (align == 0U) {
        return value;
    }

    return (value + align - 1U) / align * align;
}

static uint32_t tone_update_addr_to_offset(uint32_t addr)
{
    return addr - TONE_FLASH_BASE_ADDR;
}

static lisa_device_t *tone_update_get_flash(void)
{
    lisa_device_t *flash = lisa_device_get("flash0");

    if (flash == NULL || !lisa_device_ready(flash)) {
        return NULL;
    }

    return flash;
}

static int tone_update_download_temp_image(const char *url,
                                           uint32_t expected_size,
                                           const uint8_t expected_md5[16],
                                           bool *should_stop)
{
    tone_corehttp_url_t corehttp_url;
    NetworkContext_t network_ctx;
    TransportInterface_t transport = {0};
    HTTPRequestHeaders_t request_headers;
    HTTPResponse_t response = {0};
    HTTPResponse_t recv_response = {0};
    lisa_device_t *flash = NULL;
    const lisa_flash_parameters_t *params;
    const lisa_flash_pages_layout_t *layout;
    uint8_t *header_buf = NULL;
    uint8_t *response_buf = NULL;
    uint8_t *read_buf = NULL;
    uint8_t *write_buf = NULL;
    size_t layout_size = 0U;
    uint32_t erase_block;
    uint32_t write_block;
    uint32_t erase_value;
    uint32_t erase_size;
    uint32_t temp_addr;
    uint32_t downloaded = 0U;
    uint32_t flash_written = 0U;
    uint32_t pending_len = 0U;
    uint8_t actual_md5[16];
    mbedtls_md5_context md5_ctx;
    HTTPStatus_t http_status;
    bool md5_started = false;
    uint32_t write_buf_capacity;
    int ret = -1;

    if (url == NULL || expected_md5 == NULL || expected_size == 0U || expected_size > tone_update_get_temp_size_limit()) {
        return -1;
    }

    memset(&network_ctx, 0, sizeof(network_ctx));
    network_ctx.socket_fd = -1;

    if (tone_corehttp_parse_url(url, &corehttp_url) != 0) {
        return -1;
    }

    flash = tone_update_get_flash();
    if (flash == NULL) {
        LOGE("flash device is not ready");
        return -1;
    }

    params = lisa_flash_get_parameters(flash);
    layout = lisa_flash_page_layout(flash, &layout_size);
    erase_block = (layout != NULL && layout_size > 0U) ? (uint32_t)layout[0].pages_size : TONE_UPDATE_HTTP_READ_CHUNK;
    write_block = (params != NULL) ? (uint32_t)lisa_flash_params_get_write_block_size(params) : 1U;
    erase_value = (params != NULL) ? (uint32_t)lisa_flash_params_get_erase_value(params) : 0xffU;
    if (erase_block == 0U) {
        erase_block = TONE_UPDATE_HTTP_READ_CHUNK;
    }
    if (write_block == 0U) {
        write_block = 1U;
    }
    erase_size = tone_update_align_up(expected_size, erase_block);
    temp_addr = tone_update_get_temp_addr();

    write_buf_capacity = TONE_UPDATE_HTTP_READ_CHUNK + write_block;
    header_buf = lisa_mem_alloc(TONE_UPDATE_COREHTTP_DOWNLOAD_HDR_BUF);
    response_buf = lisa_mem_alloc(TONE_UPDATE_COREHTTP_DOWNLOAD_RESP_BUF);
    read_buf = lisa_mem_alloc(TONE_UPDATE_HTTP_READ_CHUNK);
    write_buf = lisa_mem_alloc(write_buf_capacity);
    if (header_buf == NULL || response_buf == NULL || read_buf == NULL || write_buf == NULL) {
        goto out;
    }

    memset(write_buf, (int)erase_value, write_buf_capacity);

    if (tone_corehttp_connect(&corehttp_url, &network_ctx) != 0) {
        goto out;
    }

    transport.send = tone_corehttp_transport_send;
    transport.recv = tone_corehttp_transport_recv;
    transport.pNetworkContext = &network_ctx;

    if (tone_corehttp_init_request(&request_headers,
                                   header_buf,
                                   TONE_UPDATE_COREHTTP_DOWNLOAD_HDR_BUF,
                                   &corehttp_url,
                                   HTTP_METHOD_GET,
                                   sizeof(HTTP_METHOD_GET) - 1U) != 0) {
        goto out;
    }

    response.pBuffer = response_buf;
    response.bufferLen = TONE_UPDATE_COREHTTP_DOWNLOAD_RESP_BUF;
    response.getTime = tone_corehttp_get_time_ms;

    LOGI("tone temp download url=%s expected_size=%u", url, expected_size);

    http_status = HTTPClient_Send(&transport,
                                  &request_headers,
                                  NULL,
                                  0U,
                                  &response,
                                  0U);
    if (http_status != HTTPSuccess) {
        LOGE("send tone temp request failed, status=%s", HTTPClient_strerror(http_status));
        goto out;
    }

    LOGI("tone temp download status=%u content_length=%u initial_body=%u",
         response.statusCode,
         (uint32_t)response.contentLength,
         (uint32_t)response.bodyLen);

    if (response.statusCode != 200U) {
        LOGE("tone temp download status mismatch, status=%u", response.statusCode);
        goto out;
    }

    if (response.contentLength != expected_size) {
        LOGE("tone temp download size mismatch, expected=%u actual=%u",
             expected_size,
             (uint32_t)response.contentLength);
        goto out;
    }

    if (lisa_flash_erase(flash, tone_update_addr_to_offset(temp_addr), erase_size) != 0) {
        LOGE("erase tone temp region failed");
        goto out;
    }

    if (should_stop != NULL && *should_stop) {
        LOGW("tone temp download interrupted before body copy");
        goto out;
    }

    mbedtls_md5_init(&md5_ctx);
    mbedtls_md5_starts(&md5_ctx);
    md5_started = true;

    if (response.bodyLen > expected_size) {
        LOGE("tone temp initial body is too large, body_len=%u expected=%u", (uint32_t)response.bodyLen, expected_size);
        goto out;
    }

    if (response.bodyLen > 0U) {
        mbedtls_md5_update(&md5_ctx, response.pBody, response.bodyLen);
        if (tone_update_download_write_chunk(flash,
                                             temp_addr,
                                             write_block,
                                             erase_value,
                                             write_buf,
                                             write_buf_capacity,
                                             &flash_written,
                                             &pending_len,
                                             response.pBody,
                                             (uint32_t)response.bodyLen) != 0) {
            goto out;
        }
        downloaded = (uint32_t)response.bodyLen;
    }

    while (downloaded < expected_size) {
        uint32_t chunk_len;

        if (should_stop != NULL && *should_stop) {
            LOGW("tone temp download interrupted");
            goto out;
        }

        memset(&recv_response, 0, sizeof(recv_response));
        recv_response.pBuffer = read_buf;
        recv_response.bufferLen = TONE_UPDATE_HTTP_READ_CHUNK;

        http_status = HTTPClient_Recv(&transport, &recv_response);
        if (http_status != HTTPSuccess) {
            LOGE("recv tone temp chunk failed, status=%s, downloaded=%u, expected=%u",
                 HTTPClient_strerror(http_status),
                 downloaded,
                 expected_size);
            goto out;
        }

        chunk_len = (uint32_t)recv_response.bufferLen;
        if (chunk_len == 0U) {
            LOGE("tone temp download early eof, downloaded=%u, expected=%u, eof=%d",
                 downloaded,
                 expected_size,
                 recv_response.eof);
            goto out;
        }

        if (chunk_len > (expected_size - downloaded)) {
            LOGE("tone temp download overflow, chunk_len=%u, downloaded=%u, expected=%u",
                 chunk_len,
                 downloaded,
                 expected_size);
            goto out;
        }

        mbedtls_md5_update(&md5_ctx, read_buf, chunk_len);
        if (tone_update_download_write_chunk(flash,
                                             temp_addr,
                                             write_block,
                                             erase_value,
                                             write_buf,
                                             write_buf_capacity,
                                             &flash_written,
                                             &pending_len,
                                             read_buf,
                                             chunk_len) != 0) {
            goto out;
        }

        downloaded += chunk_len;
    }

    if (tone_update_download_finish_write(flash,
                                          temp_addr,
                                          write_block,
                                          erase_value,
                                          write_buf,
                                          &flash_written,
                                          pending_len) != 0) {
        goto out;
    }

    mbedtls_md5_finish(&md5_ctx, actual_md5);
    mbedtls_md5_free(&md5_ctx);
    md5_started = false;

    if (memcmp(actual_md5, expected_md5, sizeof(actual_md5)) != 0) {
        LOGE("tone temp md5 mismatch");
        goto out;
    }

    ret = 0;

out:
    if (md5_started) {
        mbedtls_md5_free(&md5_ctx);
    }
    tone_corehttp_disconnect(&network_ctx);
    if (header_buf != NULL) {
        lisa_mem_free(header_buf);
    }
    if (response_buf != NULL) {
        lisa_mem_free(response_buf);
    }
    if (read_buf != NULL) {
        lisa_mem_free(read_buf);
    }
    if (write_buf != NULL) {
        lisa_mem_free(write_buf);
    }
    return ret;
}

static void tone_update_task_worker(void *user_data, bool *should_stop)
{
    tone_update_task_ctx_t *ctx = (tone_update_task_ctx_t *)user_data;
    tone_update_api_response_t resp;
    char *body = NULL;
    size_t body_size;

    if (ctx == NULL) {
        return;
    }

    LOGI("start tone update for speaker=%s", ctx->cloud_desc.speaker_id);

    body_size = tone_update_api_request_body_size();
    if (body_size == 0U) {
        LOGE("measure tone-bin request body failed");
        return;
    }

    body = lisa_mem_alloc((uint32_t)body_size);
    if (body == NULL) {
        LOGE("alloc tone-bin request body failed, size=%u", (unsigned int)body_size);
        return;
    }

    if (tone_update_api_build_request_body(body, body_size) != 0) {
        LOGE("build tone-bin request body failed, size=%u", (unsigned int)body_size);
        goto out;
    }

    if (tone_update_post_manifest(ctx->api_url, body, &resp) != 0) {
        LOGE("request tone-bin manifest failed, api_url=%s", ctx->api_url);
        goto out;
    }

    LOGI("tone-bin manifest url=%s size=%u", resp.url, resp.size);

    if (should_stop != NULL && *should_stop) {
        goto out;
    }

    if (tone_update_mark_download_start(&ctx->cloud_desc, resp.size, resp.md5) != 0) {
        LOGE("mark tone download start failed");
        goto out;
    }

    if (tone_update_download_temp_image(resp.url, resp.size, resp.md5, should_stop) != 0) {
        LOGE("download tone temp image failed");
        tone_update_abort();
        goto out;
    }

    if (tone_update_mark_temp_ready(resp.size, resp.md5) != 0) {
        LOGE("mark tone temp ready failed");
        tone_update_abort();
        goto out;
    }

    if (tone_update_copy_temp_to_active() != 0) {
        LOGE("copy tone temp to active failed");
        goto out;
    }

    LOGI("tone update finished for speaker=%s", ctx->cloud_desc.speaker_id);

out:
    if (body != NULL) {
        lisa_mem_free(body);
    }
}

static void tone_update_task_complete(void *user_data, bool completed, bool interrupted)
{
    tone_update_task_ctx_t *ctx = (tone_update_task_ctx_t *)user_data;

    LOGI("tone update task complete completed=%d interrupted=%d", completed, interrupted);
    s_tone_update_task = NULL;

    if (ctx != NULL) {
        lisa_mem_free(ctx);
    }
}

int tone_update_start_async(const tone_cloud_desc_t *cloud_desc)
{
    tone_update_task_ctx_t *ctx = NULL;
    const struct app_datas *app_datas;
    const char *auth_url;

    if (cloud_desc == NULL || cloud_desc->speaker_id[0] == '\0') {
        return -1;
    }

    if (s_tone_update_task != NULL || tone_update_is_busy()) {
        LOGW("tone update already running");
        return -1;
    }

    app_datas = get_app_datas();
    auth_url = app_datas->staging_mode ? app_datas->token_url_staging : app_datas->token_url;
    if (auth_url == NULL || auth_url[0] == '\0') {
        auth_url = app_datas->staging_mode ? TONE_UPDATE_AUTH_URL_STAGING : TONE_UPDATE_AUTH_URL_DEFAULT;
    }

    ctx = lisa_mem_calloc(1, sizeof(*ctx));
    if (ctx == NULL) {
        return -1;
    }

    memcpy(&ctx->cloud_desc, cloud_desc, sizeof(*cloud_desc));
    if (tone_update_api_resolve_url(auth_url, ctx->api_url, sizeof(ctx->api_url)) != 0) {
        LOGE("resolve tone-bin api url failed");
        lisa_mem_free(ctx);
        return -1;
    }

    s_tone_update_task = async_task_create("tone_update",
                                           TONE_UPDATE_TASK_STACK_SIZE,
                                           TONE_UPDATE_TASK_PRIORITY,
                                           tone_update_task_worker,
                                           tone_update_task_complete,
                                           ctx);
    if (s_tone_update_task == NULL) {
        lisa_mem_free(ctx);
        return -1;
    }

    if (async_task_start(s_tone_update_task) != 0) {
        async_task_destroy(s_tone_update_task);
        s_tone_update_task = NULL;
        lisa_mem_free(ctx);
        return -1;
    }

    return 0;
}
