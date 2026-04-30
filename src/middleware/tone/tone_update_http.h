#ifndef __LISTENAI_TONE_UPDATE_HTTP_H__
#define __LISTENAI_TONE_UPDATE_HTTP_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t total_bytes;
    uint8_t next_percent;
    bool logged_first_chunk;
    bool logged_complete;
} tone_update_progress_t;

const char *tone_update_http_result_name(int ret);
void tone_update_progress_init(tone_update_progress_t *progress, uint32_t total_bytes);
bool tone_update_progress_should_log(tone_update_progress_t *progress, uint32_t downloaded_bytes, uint8_t *out_percent);
uint32_t tone_update_http_average_rate_kib_s(uint32_t bytes, uint32_t elapsed_ms);
void tone_update_http_make_preview(const char *src, char *dst, size_t dst_size);

#endif
