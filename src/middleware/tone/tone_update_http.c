#include "tone_update_http.h"

#include <stdint.h>
#include <string.h>

typedef uint32_t UINT32;
typedef char CHAR;

#include "API/HTTPClientCommon.h"

const char *tone_update_http_result_name(int ret)
{
    switch (ret) {
    case HTTP_CLIENT_SUCCESS:
        return "SUCCESS";
    case HTTP_CLIENT_UNKNOWN_ERROR:
        return "UNKNOWN_ERROR";
    case HTTP_CLIENT_ERROR_INVALID_HANDLE:
        return "INVALID_HANDLE";
    case HTTP_CLIENT_ERROR_NO_MEMORY:
        return "NO_MEMORY";
    case HTTP_CLIENT_ERROR_SOCKET_INVALID:
        return "SOCKET_INVALID";
    case HTTP_CLIENT_ERROR_SOCKET_CANT_SET:
        return "SOCKET_CANT_SET";
    case HTTP_CLIENT_ERROR_SOCKET_RESOLVE:
        return "SOCKET_RESOLVE";
    case HTTP_CLIENT_ERROR_SOCKET_CONNECT:
        return "SOCKET_CONNECT";
    case HTTP_CLIENT_ERROR_SOCKET_TIME_OUT:
        return "SOCKET_TIME_OUT";
    case HTTP_CLIENT_ERROR_SOCKET_RECV:
        return "SOCKET_RECV";
    case HTTP_CLIENT_ERROR_SOCKET_SEND:
        return "SOCKET_SEND";
    case HTTP_CLIENT_ERROR_HEADER_RECV:
        return "HEADER_RECV";
    case HTTP_CLIENT_ERROR_HEADER_NOT_FOUND:
        return "HEADER_NOT_FOUND";
    case HTTP_CLIENT_ERROR_HEADER_BIG_CLUE:
        return "HEADER_BIG_CLUE";
    case HTTP_CLIENT_ERROR_HEADER_NO_LENGTH:
        return "HEADER_NO_LENGTH";
    case HTTP_CLIENT_ERROR_CHUNK_TOO_BIG:
        return "CHUNK_TOO_BIG";
    case HTTP_CLIENT_ERROR_AUTH_HOST:
        return "AUTH_HOST";
    case HTTP_CLIENT_ERROR_AUTH_PROXY:
        return "AUTH_PROXY";
    case HTTP_CLIENT_ERROR_BAD_VERB:
        return "BAD_VERB";
    case HTTP_CLIENT_ERROR_LONG_INPUT:
        return "LONG_INPUT";
    case HTTP_CLIENT_ERROR_BAD_STATE:
        return "BAD_STATE";
    case HTTP_CLIENT_ERROR_CHUNK:
        return "CHUNK";
    case HTTP_CLIENT_ERROR_BAD_URL:
        return "BAD_URL";
    case HTTP_CLIENT_ERROR_BAD_HEADER:
        return "BAD_HEADER";
    case HTTP_CLIENT_ERROR_BUFFER_RSIZE:
        return "BUFFER_RSIZE";
    case HTTP_CLIENT_ERROR_BAD_AUTH:
        return "BAD_AUTH";
    case HTTP_CLIENT_ERROR_AUTH_MISMATCH:
        return "AUTH_MISMATCH";
    case HTTP_CLIENT_ERROR_NO_DIGEST_TOKEN:
        return "NO_DIGEST_TOKEN";
    case HTTP_CLIENT_ERROR_NO_DIGEST_ALG:
        return "NO_DIGEST_ALG";
    case HTTP_CLIENT_ERROR_SOCKET_BIND:
        return "SOCKET_BIND";
    case HTTP_CLIENT_ERROR_TLS_NEGO:
        return "TLS_NEGO";
    case HTTP_CLIENT_ERROR_NOT_IMPLEMENTED:
        return "NOT_IMPLEMENTED";
    case HTTP_CLIENT_EOS:
        return "EOS";
    default:
        return "UNKNOWN";
    }
}

void tone_update_progress_init(tone_update_progress_t *progress, uint32_t total_bytes)
{
    if (progress == NULL) {
        return;
    }

    memset(progress, 0, sizeof(*progress));
    progress->total_bytes = total_bytes;
    progress->next_percent = 10U;
}

bool tone_update_progress_should_log(tone_update_progress_t *progress, uint32_t downloaded_bytes, uint8_t *out_percent)
{
    uint32_t percent;

    if (progress == NULL || out_percent == NULL || progress->total_bytes == 0U || downloaded_bytes == 0U) {
        return false;
    }

    if (downloaded_bytes >= progress->total_bytes) {
        if (progress->logged_complete) {
            return false;
        }

        progress->logged_complete = true;
        progress->logged_first_chunk = true;
        progress->next_percent = 110U;
        *out_percent = 100U;
        return true;
    }

    percent = (downloaded_bytes * 100U) / progress->total_bytes;
    if (percent == 0U) {
        percent = 1U;
    }

    if (!progress->logged_first_chunk) {
        progress->logged_first_chunk = true;
        while (progress->next_percent <= percent && progress->next_percent < 100U) {
            progress->next_percent += 10U;
        }
        *out_percent = (uint8_t)percent;
        return true;
    }

    if (percent < progress->next_percent) {
        return false;
    }

    while (progress->next_percent <= percent && progress->next_percent < 100U) {
        progress->next_percent += 10U;
    }
    *out_percent = (uint8_t)percent;
    return true;
}

uint32_t tone_update_http_average_rate_kib_s(uint32_t bytes, uint32_t elapsed_ms)
{
    uint64_t bytes_per_sec;

    if (bytes == 0U || elapsed_ms == 0U) {
        return 0U;
    }

    bytes_per_sec = ((uint64_t)bytes * 1000U) / (uint64_t)elapsed_ms;
    return (uint32_t)(bytes_per_sec / 1024U);
}

void tone_update_http_make_preview(const char *src, char *dst, size_t dst_size)
{
    size_t src_len;

    if (dst == NULL || dst_size == 0U) {
        return;
    }

    dst[0] = '\0';
    if (src == NULL) {
        return;
    }

    src_len = strlen(src);
    if (src_len + 1U <= dst_size) {
        memcpy(dst, src, src_len + 1U);
        return;
    }

    if (dst_size <= 4U) {
        memcpy(dst, src, dst_size - 1U);
        dst[dst_size - 1U] = '\0';
        return;
    }

    memcpy(dst, src, dst_size - 4U);
    memcpy(dst + dst_size - 4U, "...", 4U);
}
