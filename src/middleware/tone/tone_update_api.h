#ifndef __LISTENAI_TONE_UPDATE_API_H__
#define __LISTENAI_TONE_UPDATE_API_H__

#include <stddef.h>
#include <stdint.h>

typedef struct {
    char url[512];
    uint32_t size;
    uint8_t md5[16];
} tone_update_api_response_t;

size_t tone_update_api_text_count(void);
const char *tone_update_api_text_at(size_t index);
size_t tone_update_api_request_body_size(void);
int tone_update_api_build_request_body(char *buf, size_t buf_size);
int tone_update_api_resolve_url(const char *token_url, char *buf, size_t buf_size);
int tone_update_api_parse_response(const char *json, size_t json_len, tone_update_api_response_t *out);

#endif
