#include "tone_update_api.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "cJSON.h"

#define TONE_UPDATE_API_PATH "/v1/tts/tone-bin"

#if defined(__GNUC__)
#define TONE_UPDATE_API_WEAK __attribute__((weak))
#else
#define TONE_UPDATE_API_WEAK
#endif

static const char *const s_tone_texts[] = {
    "我在",
    "网络连接成功",
    "网络连接失败",
    "我没听清，请再说一遍",
    "操作超时",
    "网络未连接，请检查网络",
    "闹钟提醒",
    "认证失败",
    "进入配网模式",
    "退出配网模式",
    "配网成功",
    "恢复出厂设置",
    "好的",
};

static int tone_update_api_decode_hex_nibble(char ch)
{
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }

    ch = (char)tolower((unsigned char)ch);
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }

    return -1;
}

static int tone_update_api_decode_md5_hex(const char *hex, uint8_t out_md5[16])
{
    size_t index;

    if (hex == NULL || out_md5 == NULL || strlen(hex) != 32U) {
        return -1;
    }

    for (index = 0; index < 16U; ++index) {
        int high = tone_update_api_decode_hex_nibble(hex[index * 2U]);
        int low = tone_update_api_decode_hex_nibble(hex[index * 2U + 1U]);

        if (high < 0 || low < 0) {
            return -1;
        }

        out_md5[index] = (uint8_t)((high << 4) | low);
    }

    return 0;
}

static void tone_update_api_normalize_download_url(char *url)
{
    static const char https_prefix[] = "https://";

    if (url == NULL) {
        return;
    }

    if (strncmp(url, https_prefix, sizeof(https_prefix) - 1U) == 0) {
        memmove(url + 4, url + 5, strlen(url + 5) + 1U);
    }
}

static size_t tone_update_api_default_text_count(void)
{
    return sizeof(s_tone_texts) / sizeof(s_tone_texts[0]);
}

static const char *tone_update_api_default_text_at(size_t index)
{
    if (index >= tone_update_api_default_text_count()) {
        return NULL;
    }

    return s_tone_texts[index];
}

TONE_UPDATE_API_WEAK size_t tone_update_api_text_count(void)
{
    return tone_update_api_default_text_count();
}

TONE_UPDATE_API_WEAK const char *tone_update_api_text_at(size_t index)
{
    return tone_update_api_default_text_at(index);
}

static char *tone_update_api_create_request_body_json(size_t *out_json_len)
{
    cJSON *root = NULL;
    cJSON *texts = NULL;
    cJSON *text = NULL;
    char *json = NULL;
    char *result = NULL;
    size_t index;

    if (out_json_len != NULL) {
        *out_json_len = 0U;
    }

    root = cJSON_CreateObject();
    if (root == NULL) {
        goto out;
    }

    if (!cJSON_AddStringToObject(root, "packageType", "raw")) {
        goto out;
    }

    texts = cJSON_AddArrayToObject(root, "texts");
    if (texts == NULL) {
        goto out;
    }

    for (index = 0; index < tone_update_api_text_count(); ++index) {
        const char *value = tone_update_api_text_at(index);

        if (value == NULL) {
            goto out;
        }

        text = cJSON_CreateString(value);
        if (text == NULL || !cJSON_AddItemToArray(texts, text)) {
            if (text != NULL) {
                cJSON_Delete(text);
                text = NULL;
            }
            goto out;
        }
        text = NULL;
    }

    json = cJSON_PrintUnformatted(root);
    if (json == NULL) {
        goto out;
    }

    if (out_json_len != NULL) {
        *out_json_len = strlen(json) + 1U;
    }

    result = json;
    json = NULL;

out:
    if (json != NULL) {
        cJSON_free(json);
    }
    if (text != NULL) {
        cJSON_Delete(text);
    }
    if (root != NULL) {
        cJSON_Delete(root);
    }
    return result;
}

size_t tone_update_api_request_body_size(void)
{
    size_t json_len = 0U;
    char *json = tone_update_api_create_request_body_json(&json_len);

    if (json != NULL) {
        cJSON_free(json);
    }

    return json_len;
}

int tone_update_api_build_request_body(char *buf, size_t buf_size)
{
    char *json = NULL;
    size_t index;
    size_t json_len = 0U;
    int ret = -1;

    if (buf == NULL || buf_size == 0U) {
        return -1;
    }

    json = tone_update_api_create_request_body_json(&json_len);
    if (json == NULL) {
        goto out;
    }

    if (json_len > buf_size) {
        goto out;
    }

    memcpy(buf, json, json_len);

    for (index = 0; index < tone_update_api_text_count(); ++index) {
        const char *value = tone_update_api_text_at(index);

        if (value == NULL || strstr(buf, value) == NULL) {
            goto out;
        }
    }

    ret = 0;

out:
    if (json != NULL) {
        cJSON_free(json);
    }
    return ret;
}

int tone_update_api_resolve_url(const char *token_url, char *buf, size_t buf_size)
{
    static const char auth_suffix[] = "/v1/auth/tokens";
    const char *base_end = NULL;
    size_t base_len;

    if (token_url == NULL || buf == NULL || buf_size == 0U) {
        return -1;
    }

    base_end = strstr(token_url, auth_suffix);
    if (base_end == NULL) {
        base_end = strstr(token_url, "/v1/");
    }
    if (base_end == NULL) {
        base_end = token_url + strlen(token_url);
    }

    base_len = (size_t)(base_end - token_url);
    if (base_len == 0U || base_len + strlen(TONE_UPDATE_API_PATH) + 1U > buf_size) {
        return -1;
    }

    memcpy(buf, token_url, base_len);
    strcpy(buf + base_len, TONE_UPDATE_API_PATH);
    return 0;
}

int tone_update_api_parse_response(const char *json, size_t json_len, tone_update_api_response_t *out)
{
    cJSON *root = NULL;
    cJSON *data = NULL;
    cJSON *url = NULL;
    cJSON *size = NULL;
    cJSON *md5 = NULL;
    int ret = -1;

    if (json == NULL || json_len == 0U || out == NULL) {
        return -1;
    }

    root = cJSON_ParseWithLength(json, json_len);
    if (root == NULL) {
        goto out;
    }

    data = cJSON_GetObjectItem(root, "data");
    url = cJSON_GetObjectItem(data, "url");
    size = cJSON_GetObjectItem(data, "size");
    md5 = cJSON_GetObjectItem(data, "md5");

    if (!cJSON_IsObject(data) || !cJSON_IsString(url) || url->valuestring == NULL ||
        !cJSON_IsNumber(size) || size->valuedouble <= 0.0 ||
        !cJSON_IsString(md5) || md5->valuestring == NULL) {
        goto out;
    }

    if (strlen(url->valuestring) >= sizeof(out->url)) {
        goto out;
    }

    memset(out, 0, sizeof(*out));
    strcpy(out->url, url->valuestring);
    tone_update_api_normalize_download_url(out->url);
    out->size = (uint32_t)size->valuedouble;
    if (tone_update_api_decode_md5_hex(md5->valuestring, out->md5) != 0) {
        goto out;
    }

    ret = 0;

out:
    if (root != NULL) {
        cJSON_Delete(root);
    }
    return ret;
}
